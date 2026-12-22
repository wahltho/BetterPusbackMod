/* CDDL-1.0; see the project's LICENSE. */
#include "airport_cache_service.h"
#include "airport_catalog/transport.hpp"
#include <algorithm>
#include <cassert>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <thread>
#ifndef _WIN32
#include <cerrno>
#include <csignal>
#include <fcntl.h>
#include <unistd.h>
#endif

using namespace bpapt::wire;
extern size_t fake_adopt_steps, fake_releases, fake_live_catalogs;

namespace {
using Service = std::unique_ptr<bp_airport_cache_service_t,
    decltype(&bp_airport_cache_destroy)>;
bool exists(const std::string &path) { return std::ifstream(path).good(); }
void tick_pause() { std::this_thread::sleep_for(std::chrono::milliseconds(1)); }
double elapsed(Clock::time_point start) {
    return std::chrono::duration<double, std::milli>(Clock::now()-start).count();
}
double max_poll = 0;
Service start(const std::string &root, const std::string &plugin, bool force = false) {
    Service s(bp_airport_cache_start(root.c_str(), plugin.c_str(), force), bp_airport_cache_destroy);
    assert(s); return s;
}
bp_airport_cache_state_t poll(Service &s, bp_airport_catalog_t **owner) {
    auto tick = Clock::now();
    auto state = bp_airport_cache_poll(s.get(), owner);
    max_poll = std::max(max_poll, elapsed(tick));
    assert((state == BP_CACHE_READY) == (*owner != nullptr));
    return state;
}
void run(const std::string &root, const std::string &plugin,
    bp_airport_cache_state_t expected, bool grant, bool force = false,
    bool early_start = false) {
    const auto releases = fake_releases;
    auto s = start(root, plugin, force);
    if (early_start) {
        auto tick = Clock::now();
        while (!exists(root+"/prepared") && elapsed(tick) < 5000) tick_pause();
        assert(exists(root+"/prepared") && !exists(root+"/published"));
        assert(fake_releases == releases);
    }
    bp_airport_catalog_t *owner = nullptr;
    auto begin = Clock::now();
    bp_airport_cache_state_t state;
    bool progress = false;
    size_t polls = 0;
    do {
        state = poll(s, &owner); ++polls;
        if (std::string(bp_airport_cache_message(s.get())) == "P2 recheck progress") progress = true;
        if (state == BP_CACHE_PENDING) {
            assert(fake_releases == releases);
            tick_pause();
        }
    } while (state == BP_CACHE_PENDING && elapsed(begin) < 10000);
    std::cout << root.substr(root.find_last_of("/\\")+1) << ": " << state << " "
        << bp_airport_cache_message(s.get()) << " (" << polls << " polls)" << std::endl;
    assert(state == expected);
    if (root.find("/absolute-warning") != std::string::npos)
        assert(std::strstr(bp_airport_cache_message(s.get()), "absolute-airport-source-unsupported"));
    assert(fake_releases == releases + (expected == BP_CACHE_READY ? 1 : 0));
    assert((exists(root+"/published") || exists(root+"/granted")) == grant);
    if (expected == BP_CACHE_READY) {
        auto *transferred = owner;
        assert(poll(s, &owner) == BP_CACHE_STOPPED && !owner);
        s.reset();
        assert(fake_live_catalogs == 1); // Must not be destroyed with service.
        bp_airport_catalog_destroy(transferred);
    } else s.reset();
    assert(fake_live_catalogs == 0);
    if (root.find("/progress") != std::string::npos) assert(progress);
    if (root.find("/large") != std::string::npos) assert(polls > 5 && fake_adopt_steps >= 80);
    if (root.find("/delayed-exit") != std::string::npos ||
        root.find("/early-eof") != std::string::npos) assert(elapsed(begin) >= 380);
}
void cancelled(const std::string &root, const std::string &plugin,
    const std::string &marker, bool death, bool asynchronous = false) {
    auto s = start(root, plugin);
    bp_airport_catalog_t *owner = nullptr;
    auto begin = Clock::now();
    while (!exists(root+marker) && elapsed(begin) < 5000) {
        assert(poll(s, &owner) == BP_CACHE_PENDING); tick_pause();
    }
    assert(exists(root+marker));
    if (death) std::_Exit(0); // Deliberately skip all service cleanup.
    const auto tick = Clock::now();
    auto releases = fake_releases;
    if (asynchronous) {
        assert(!bp_airport_cache_retired(s.get()));
        bp_airport_cache_cancel(s.get());
        assert(elapsed(tick) < 50);
        assert(poll(s, &owner) == BP_CACHE_STOPPED && !owner);
        while (!bp_airport_cache_retired(s.get()) && elapsed(tick) < 1000) tick_pause();
        assert(bp_airport_cache_retired(s.get()));
        auto reap = Clock::now();
        s.reset();
        assert(elapsed(reap) < 50 && fake_live_catalogs == 0);
    }
    s.reset();
    assert(elapsed(tick) < 1000 && fake_releases == releases && fake_live_catalogs == 0);
    std::cout << "cancel " << root << ": " << elapsed(tick) << " ms" << std::endl;
}
void bootstrap(const std::string &root, const std::string &plugin, bool invalid) {
    Invocation inv; inv.epoch = 100;
    std::string error;
    assert(random_nonce(inv, error));
    auto child = spawn(plugin, root, false, inv, error);
    assert(child);
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    assert(!exists(root+"/prepared"));
    if (invalid) {
        Bytes bad = start_body(); bad.back() ^= 1;
        auto f = frame(inv, 1, Type::Start, bad);
        size_t off = 0;
        while (off < f.size()) {
            size_t n;
            Io io = child->write(f.data()+off, 1, n);
            assert(io == Io::Data || io == Io::Again);
            off += n; if (!n) tick_pause();
        }
        auto tick = Clock::now();
        while (child->exit() == Exit::Running && elapsed(tick) < 5000) tick_pause();
        assert(child->exit() == Exit::Failure);
    }
    child.reset();
    assert(!exists(root+"/prepared"));
}
#ifndef _WIN32
void supervisor_death(const std::string &root, const std::string &plugin) {
    auto s = start(root, plugin);
    bp_airport_catalog_t *owner = nullptr;
    auto tick = Clock::now();
    while (!exists(root+"/prepared") && elapsed(tick) < 5000) {
        assert(poll(s, &owner) == BP_CACHE_PENDING); tick_pause();
    }
    pid_t worker = 0, supervisor = 0, group = 0;
    std::ifstream(root+"/prepared") >> worker >> supervisor >> group;
    assert(worker > 0 && supervisor > 0 && group == supervisor && worker != supervisor);
    assert(kill(supervisor, SIGKILL) == 0);
    tick = Clock::now();
    bp_airport_cache_state_t state;
    do { state = poll(s, &owner); if (state == BP_CACHE_PENDING) tick_pause(); }
    while (state == BP_CACHE_PENDING && elapsed(tick) < 1000);
    assert(state == BP_CACHE_FAILED && !owner);
    assert(std::strstr(bp_airport_cache_message(s.get()), "supervisor exited unexpectedly"));
    assert(bp_airport_cache_retired(s.get()));
    std::cout << "supervisor death detected: " << elapsed(tick) << " ms" << std::endl;
}
#endif
}

int main(int argc, char **argv) {
    assert(argc == 4 || argc == 5);
    const std::string base = argv[1], real = argv[2], fault = argv[3];
#ifndef _WIN32
    int fd = open("/dev/null", O_RDONLY);
    assert(fd >= 0 && dup2(fd, 100) == 100);
    close(fd);
#endif
    if (argc == 5) { cancelled(base+"/death", real, "/prepared", true); return 1; }
    bootstrap(base+"/no-start", real, false);
    bootstrap(base+"/bad-start", real, true);
    run(base+"/early-start", real, BP_CACHE_READY, true, false, true);
    run(base+"/large", real, BP_CACHE_READY, true);
    run(base+"/empty", real, BP_CACHE_READY, true);
    run(base+"/hit", real, BP_CACHE_READY, true);
    run(base+"/hit", real, BP_CACHE_READY, true, true);
    std::string outcome;
    std::ifstream(base+"/hit/published") >> outcome;
    assert(outcome == "MISS");
    run(base+"/progress", real, BP_CACHE_READY, true);
    run(base+"/absolute-warning", real, BP_CACHE_READY, true);
    run(base+"/busy", real, BP_CACHE_BUSY, false);
    run(base+"/prepare-retry", real, BP_CACHE_BUSY, false);
    run(base+"/publish-retry", real, BP_CACHE_BUSY, false);
    run(base+"/prepare-fail", real, BP_CACHE_FAILED, false);
    run(base+"/publish-fail", real, BP_CACHE_FAILED, false);
    run(base+"/invalid", real, BP_CACHE_FAILED, false);
    run(base+"/lower-ident", real, BP_CACHE_FAILED, false);
    run(base+"/lower-icao", real, BP_CACHE_FAILED, false);
    run(base+"/heading-360", real, BP_CACHE_FAILED, false);
    run(base+"/adopt-fail", real, BP_CACHE_FAILED, false);
    run(base+"/missing", base+"/no-such-plugin/BetterPushback.xpl", BP_CACHE_FAILED, false);
    cancelled(base+"/block", real, "/prepared", false);
    cancelled(base+"/async-block", real, "/prepared", false, true);
#ifndef _WIN32
    supervisor_death(base+"/supervisor-death", real);
    cancelled(base+"/cancel-p2", real, "/p2", false);
    assert(exists(base+"/cancel-p2/authorization-denied") && !exists(base+"/cancel-p2/published"));
#endif
    for (const char *name : {"digest", "wrong-epoch", "wrong-nonce", "sequence", "overlong",
        "truncated", "prepared-mismatch", "premature-done", "duplicate-ident"})
        run(base+"/"+name, fault, BP_CACHE_FAILED, false);
    run(base+"/forced-hit", fault, BP_CACHE_FAILED, false, true);
    run(base+"/forced-hit", fault, BP_CACHE_READY, true);
    for (const char *name : {"done-mismatch", "trailing", "duplicate", "bad-exit"})
        run(base+"/"+name, fault, BP_CACHE_FAILED, true);
    run(base+"/fragmented", fault, BP_CACHE_READY, true);
    run(base+"/split-data", fault, BP_CACHE_READY, true);
    run(base+"/delayed-exit", fault, BP_CACHE_READY, true);
    run(base+"/early-eof", fault, BP_CACHE_READY, true);
    run(base+"/early-eof-fail", fault, BP_CACHE_FAILED, true);
    cancelled(base+"/postgrant", fault, "/granted", false);
    cancelled(base+"/async-postgrant", fault, "/granted", false, true);
    std::cout << "Maximum observed parent poll: " << max_poll << " ms" << std::endl;
#ifndef _WIN32
    close(100);
#endif
}
