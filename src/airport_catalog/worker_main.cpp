/* CDDL-1.0; see the project's LICENSE. */
#include "cache_store.hpp"
#include "query_wire.hpp"
#include "transport.hpp"
#include <stdexcept>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace bpapt { namespace wire {
namespace {

class Worker {
public:
    Invocation inv;
    bool bootstrap() { return receive(Type::Start, start_body()) && worker_control_quiet(); }
    int run(const std::string &root, bool force) {
        const auto start = Clock::now();
        std::string error;
        auto transaction = prepare_cache(root, force, &Worker::progress, this, error);
        if (!transaction) return fail(error, retryable(error));
        if (!healthy_ || !worker_control_quiet()) return 1;

        const auto &image = transaction->image();
        if (image.airports.size() > max_airports || image.ramps.size() > max_ramps)
            return fail("airport cache query count limit exceeded");
        Receipt r;
        r.invocation = inv;
        r.identity = transaction->identity();
        r.key = transaction->key(); r.persistent = transaction->persistent_digest();
        r.outcome = transaction->hit() ? Outcome::Hit : Outcome::Miss;
        r.airports = uint32_t(image.airports.size()); r.ramps = uint32_t(image.ramps.size());
        r.bytes = uint64_t(r.airports)*airport_size + uint64_t(r.ramps)*ramp_size;
        if (!valid_counts(r.airports, r.ramps, r.bytes)) return fail("invalid query counts");

        Bytes part;
        part.reserve(max_data);
        r.query = query_hash_seed();
        QueryEncoder hash_encoder(image);
        while (hash_encoder.next(part)) {
            if (!worker_control_quiet()) return 1;
            r.query = hash_bytes(r.query, part.data(), part.size());
        }
        const Bytes receipt = encode_receipt(r);
        const auto prepared = Clock::now();
        if (!send(Type::Begin, receipt)) return 1;
        QueryEncoder encoder(image);
        while (encoder.next(part)) if (!send(Type::Data, part)) return 1;
        part.clear(); put64(part, r.bytes); put64(part, r.query);
        if (!send(Type::End, part) || !send(Type::Prepared, receipt)) return 1;
        if (!receive(Type::Grant, receipt) || !worker_control_quiet()) return 1;

        const auto granted = Clock::now();
        // Even HIT calls publish: the transaction owns the P2 recheck and
        // must never replace a file for an unchanged input plan.
        if (!transaction->publish(&Worker::authorize, this, error)) return fail(error, retryable(error));
        const auto published = Clock::now();
        Bytes done = receipt;
        put64(done, ms(prepared-start));
        put64(done, ms(granted-prepared));
        put64(done, ms(published-granted));
        put64(done, ms(published-start));
        return send(Type::Done, done) ? 0 : 1;
    }
    int fail(const std::string &error, bool busy = false) {
        Bytes body = diagnostic(error.empty() ? "airport cache worker failed" : error);
        body.insert(body.begin(), uint8_t(busy ? ErrorCode::Busy : ErrorCode::Failed));
        send(Type::Error, body);
        return busy ? 2 : 1;
    }
private:
    static bool authorize(void *user) {
        auto &w = *static_cast<Worker *>(user);
        return w.healthy_ && worker_control_quiet();
    }
    static bool retryable(const std::string &error) {
        return error == "BUSY" || error.compare(0, 6, "BUSY: ") == 0 ||
            error.compare(0, 7, "RETRY: ") == 0;
    }
    uint32_t in_ = 1, out_ = 1;
    bool healthy_ = true;
    bool absolute_warning_sent_ = false;
    Clock::time_point previous_;
    static uint64_t ms(Clock::duration d) {
        return uint64_t(std::chrono::duration_cast<std::chrono::milliseconds>(d).count());
    }
    bool send(Type t, const Bytes &b) {
        if (!healthy_) return false;
        Bytes f = frame(inv, out_++, t, b);
        healthy_ = worker_write(f.data(), f.size());
        return healthy_;
    }
    bool receive(Type expected, const Bytes &body) {
        uint8_t h[header_size];
        uint32_t n;
        Type type;
        if (!worker_read(h, sizeof(h)) || !parse_header(h, inv, in_++, type, n) ||
            type != expected || n != body.size()) return false;
        Bytes b(n);
        return worker_read(b.data(), b.size()) && b == body;
    }
    static void progress(const char *message, void *user) {
        auto &w = *static_cast<Worker *>(user);
        const auto now = Clock::now();
        if (!message || !w.healthy_) return;
        bool warning = std::strcmp(message, "absolute-airport-source-unsupported") == 0;
        if (warning) {
            if (w.absolute_warning_sent_) return;
            w.absolute_warning_sent_ = true;
        } else if (w.previous_ != Clock::time_point() &&
            now-w.previous_ < std::chrono::milliseconds(250)) return;
        w.previous_ = now;
        Bytes b = diagnostic(message);
        if (!b.empty()) w.send(Type::Progress, b);
    }
};

int worker(const std::vector<std::string> &args) {
    Worker w;
    if (args.size() < 7 || args[1] != "--worker" || args[2].empty() ||
        args[2].size() > max_path || (args[3] != "0" && args[3] != "1") ||
        !parse_invocation(args[4], args[5], w.inv) || args[6] != build_id ||
        !worker_endpoints(args) || !w.bootstrap()) return 1;
    // Nothing above the bootstrap gate accesses any source or cache file.
    try { return w.run(args[2], args[3] == "1"); }
    catch (const std::exception &e) { return w.fail(e.what()); }
    catch (...) { return w.fail("unexpected airport cache worker error"); }
}

} } } // namespace bpapt::wire

#ifdef _WIN32
int wmain(int argc, wchar_t **argv) {
    try {
        std::vector<std::string> args;
        for (int i = 0; i < argc; ++i) {
            int n = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, argv[i], -1,
                nullptr, 0, nullptr, nullptr);
            if (!n) return 1;
            std::string s(size_t(n), '\0');
            if (!WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, argv[i], -1,
                &s[0], n, nullptr, nullptr)) return 1;
            s.pop_back(); args.push_back(std::move(s));
        }
        return bpapt::wire::worker(args);
    } catch (...) { return 1; }
}
#else
int main(int argc, char **argv) {
    try {
        if (argc > 1 && std::strcmp(argv[1], "--supervise") == 0)
            return bpapt::wire::supervise(argc, argv);
        return bpapt::wire::worker(std::vector<std::string>(argv, argv+argc));
    } catch (...) { return 1; }
}
#endif
