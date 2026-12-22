/* CDDL-1.0; see the project's LICENSE. */
#include "airport_catalog/cache_store.hpp"
#include <chrono>
#include <cstring>
#include <fstream>
#include <thread>
#ifndef _WIN32
#include <cerrno>
#include <csignal>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace bpapt {
namespace {
bool is_case(const std::string &root, const char *name) {
    return root.substr(root.find_last_of("/\\")+1) == name;
}
class Fake final : public CacheTransaction {
public:
    Fake(const std::string &root, bool force, Progress p, void *u) :
        root_(root), force_(force), progress_(p), user_(u) {
        size_t count = is_case(root, "empty") ? 0 : is_case(root, "large") ? 4096 : 1;
        for (size_t i = 0; i < count; ++i) {
            bp_airport_view_t a{};
            std::snprintf(a.ident, sizeof(a.ident), "A%05u", unsigned(i));
            std::strcpy(a.icao, "TEST");
            a.lat = 50; a.lon = 8; a.elev_ft = 300;
            a.source_tile_lat = 50; a.source_tile_lon = 8;
            a.first_ramp = uint32_t(image_.ramps.size()); a.ramp_count = 4;
            for (unsigned j = 0; j < a.ramp_count; ++j) {
                bp_ramp_view_t r{};
                std::snprintf(r.name, sizeof(r.name), "Gate %u", j);
                r.lat = 50.1; r.lon = 8.1; r.heading = 90;
                image_.ramps.push_back(r);
            }
            image_.airports.push_back(a);
        }
        if (is_case(root, "invalid")) image_.airports[0].ramp_count = 1;
        if (is_case(root, "lower-ident")) image_.airports[0].ident[0] = 'a';
        if (is_case(root, "lower-icao")) image_.airports[0].icao[0] = 't';
        if (is_case(root, "heading-360")) image_.ramps[0].heading = 360;
        if (is_case(root, "adopt-fail")) image_.airports[0].elev_ft = 999;
    }
    const QueryImage &image() const override { return image_; }
    uint64_t key() const override { return 12; }
    uint64_t persistent_digest() const override { return 34; }
    const std::string &identity() const override { return root_; }
    bool hit() const override { return is_case(root_, "hit") && !force_; }
    bool publish(Authorize authorize, void *user, std::string &error) override {
        if (is_case(root_, "progress")) {
            std::this_thread::sleep_for(std::chrono::milliseconds(275));
            progress_("P2 recheck progress", user_);
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }
        if (is_case(root_, "publish-fail")) { error = "injected publication failure"; return false; }
        if (is_case(root_, "publish-retry")) { error = "RETRY: P2 mutation"; return false; }
        if (is_case(root_, "cancel-p2")) {
            std::ofstream(root_+"/p2") << "P2";
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }
        if (!authorize(user)) {
            std::ofstream(root_+"/authorization-denied") << "cancelled";
            error = "publication no longer authorized"; return false;
        }
        std::ofstream(root_+"/published") << (hit() ? "HIT" : "MISS");
        return true;
    }
private:
    QueryImage image_;
    std::string root_;
    bool force_;
    Progress progress_;
    void *user_;
};
}

std::unique_ptr<CacheTransaction> prepare_cache(const std::string &root, bool force,
    Progress p, void *u, std::string &error) {
#ifndef _WIN32
    if (is_case(root, "block") || is_case(root, "async-block") || is_case(root, "death") ||
        is_case(root, "cancel-p2") || is_case(root, "supervisor-death"))
        std::signal(SIGTERM, SIG_IGN);
    // Test that neither the liveness endpoint nor an unrelated non-CLOEXEC
    // descriptor is inherited by the actual builder.
    for (int fd : {5, 100}) {
        struct stat st{};
        // An exec emulator/loader can reuse fd 5 for its own executable.
        // The forbidden inherited liveness endpoint is specifically a pipe.
        if (fstat(fd, &st) || (fd == 5 && !S_ISFIFO(st.st_mode))) continue;
        error = "descriptor ownership violation: fd " + std::to_string(fd);
#ifdef __linux__
        char path[512];
        ssize_t n = readlink(("/proc/self/fd/"+std::to_string(fd)).c_str(), path, sizeof(path));
        if (n > 0) error += " -> " + std::string(path, size_t(n));
#endif
        return nullptr;
    }
    std::ofstream(root+"/prepared.tmp") << getpid() << ' ' << getppid() << ' ' << getpgrp();
    std::rename((root+"/prepared.tmp").c_str(), (root+"/prepared").c_str());
#else
    std::ofstream(root+"/prepared") << "worker";
#endif
    p("Preparing fake cache", u);
    if (is_case(root, "absolute-warning")) {
        p("absolute-airport-source-unsupported", u);
        p("regular throttled progress", u);
        p("absolute-airport-source-unsupported", u);
    }
    if (is_case(root, "busy")) { error = "BUSY: airport cache writer"; return nullptr; }
    if (is_case(root, "prepare-retry")) { error = "RETRY: P1 mutation"; return nullptr; }
    if (is_case(root, "prepare-fail")) { error = "injected prepare failure"; return nullptr; }
    if (is_case(root, "block") || is_case(root, "async-block") || is_case(root, "death") ||
        is_case(root, "supervisor-death")) {
        for (;;) std::this_thread::sleep_for(std::chrono::seconds(1));
    }
    return std::unique_ptr<CacheTransaction>(new Fake(root, force, p, u));
}
}
