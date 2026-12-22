/* CDDL-1.0; see the project's LICENSE. */
#include "airport_cache_service.h"
#include "airport_catalog/catalog_owner.hpp"
#include "airport_catalog/query_wire.hpp"
#include "airport_catalog/transport.hpp"
#include <algorithm>
#include <cinttypes>
#include <stdexcept>

using namespace bpapt;
using namespace bpapt::wire;

namespace {
enum class Phase { Begin, Image, Prepared, Adopting, Grant, Done, End, Error };
constexpr size_t poll_bytes = 256*1024;
uint64_t last_epoch = 0; // The service API is main-thread owned.
}

struct bp_airport_cache_service {
    Invocation inv;
    std::unique_ptr<Transport> transport;
    bp_airport_cache_state_t state = BP_CACHE_PENDING;
    Phase phase = Phase::Begin;
    char message[max_message+1] = "Checking airport cache";
    uint32_t seq_in = 1, seq_out = 1;
    Bytes outgoing, body, receipt;
    size_t written = 0, header_used = 0, body_used = 0, data_used = 0;
    uint8_t header[header_size]{};
    Type type = Type::Error;
    bool eof = false, busy = false, absolute_warning = false, force = false;
    Receipt fields;
    uint64_t prepare_ms = 0, handoff_ms = 0, commit_ms = 0, total_ms = 0;
    QueryDecoder query;
    std::unique_ptr<CatalogAdopter> adopter;

    ~bp_airport_cache_service() { if (transport) transport->cancel(); }

    void set_message(const char *s, size_t n) noexcept {
        n = std::min(n, max_message);
        std::memcpy(message, s, n); message[n] = '\0';
    }
    void set_message(const char *s) noexcept { set_message(s, std::strlen(s)); }
    bp_airport_cache_state_t fail(const char *s) noexcept {
        set_message(s); state = BP_CACHE_FAILED;
        if (transport) transport->cancel();
        return state;
    }
    void control(Type t, const Bytes &b) {
        if (!outgoing.empty()) throw std::runtime_error("overlapping airport cache control frames");
        outgoing = frame(inv, seq_out++, t, b); written = 0;
    }
    Io flush_control(size_t &budget) {
        const size_t count = std::min(budget, outgoing.size()-written);
        size_t sent = 0;
        Io io = transport->write(outgoing.data()+written, count, sent);
        if (io == Io::Again) return io;
        if (io != Io::Data || !sent || sent > count) {
            fail(seq_out == 2 ?
                "airport cache helper refused START (missing or incompatible helper)" :
                "airport cache control pipe closed");
            return Io::Error;
        }
        written += sent; budget -= sent;
        if (written == outgoing.size()) {
            outgoing.clear();
            if (phase == Phase::Grant) phase = Phase::Done;
        }
        return Io::Data;
    }
    void next_frame() {
        ++seq_in; header_used = body_used = data_used = 0; body.clear();
    }
    void consume_frame() {
        const uint8_t *p = body.data();
        switch (type) {
        case Type::Progress:
            if ((phase != Phase::Begin && phase != Phase::Done) ||
                !valid_utf8(p, body.size())) break;
            set_message(reinterpret_cast<const char *>(p), body.size());
            if (!std::strcmp(message, "absolute-airport-source-unsupported")) absolute_warning = true;
            return;
        case Type::Error:
            if (phase == Phase::End || phase == Phase::Error ||
                p[0] > uint8_t(ErrorCode::Busy) || !valid_utf8(p+1, body.size()-1)) break;
            busy = p[0] == uint8_t(ErrorCode::Busy);
            if (busy && phase != Phase::Begin && phase != Phase::Done) break;
            phase = Phase::Error;
            set_message(reinterpret_cast<const char *>(p+1), body.size()-1);
            return;
        case Type::Begin:
            if (phase != Phase::Begin || !decode_receipt(body, inv, fields)) break;
            if (force && fields.outcome == Outcome::Hit)
                throw std::runtime_error("airport cache helper returned HIT for forced rebuild");
            receipt = body;
            query.begin(fields);
            phase = Phase::Image;
            set_message("Receiving airport cache");
            return;
        case Type::End:
            if (phase != Phase::Image || get64(p) != fields.bytes ||
                get64(p+8) != fields.query || !query.complete()) break;
            adopter.reset(new CatalogAdopter(query.take()));
            phase = Phase::Prepared;
            return;
        case Type::Prepared:
            if (phase != Phase::Prepared || body != receipt) break;
            phase = Phase::Adopting;
            set_message("Preparing airport query index");
            return;
        case Type::Done:
            if (phase != Phase::Done || !receipt_prefix(body, receipt, 32)) break;
            prepare_ms = get64(p+receipt.size());
            handoff_ms = get64(p+receipt.size()+8);
            commit_ms = get64(p+receipt.size()+16);
            total_ms = get64(p+receipt.size()+24);
            // Each duration was independently rounded down to milliseconds.
            if (prepare_ms > total_ms || handoff_ms > total_ms-prepare_ms ||
                commit_ms > total_ms-prepare_ms-handoff_ms ||
                total_ms-prepare_ms-handoff_ms-commit_ms > 2) break;
            phase = Phase::End;
            return;
        default: break;
        }
        throw std::runtime_error("unexpected airport cache frame or receipt mismatch");
    }

    bp_airport_cache_state_t poll(bp_airport_catalog_t **result) {
        if (state != BP_CACHE_PENDING) {
            if (transport) transport->exit(); // Reap a cancelled supervisor when possible.
            return state == BP_CACHE_READY ? BP_CACHE_STOPPED : state;
        }
        if (!result) return fail("airport cache result receiver missing");
        if (transport->exit() == Exit::Lost)
            return fail("airport cache supervisor exited unexpectedly");
        size_t budget = poll_bytes;
        const auto deadline = Clock::now()+std::chrono::milliseconds(2);
        while (budget && Clock::now() < deadline && !eof) {
            if (phase == Phase::Adopting) {
                constexpr size_t batch = 256;
                size_t records = std::min(batch, budget/ramp_size);
                if (!records) break;
                std::string error;
                AdoptResult adopted = adopter->step(records, error);
                budget -= records*ramp_size;
                if (adopted == AdoptResult::Failed)
                    return fail(error.empty() ? "airport cache image adoption failed" : error.c_str());
                if (adopted == AdoptResult::Ready) {
                    // PREPARED must be followed by silence until GRANT. A
                    // Windows overlapped probe may remain pending and become
                    // the first byte of the legitimate post-GRANT frame.
                    uint8_t unexpected;
                    size_t got;
                    if (transport->read(&unexpected, 1, got) != Io::Again)
                        return fail("airport cache worker did not wait for publication grant");
                    control(Type::Grant, receipt);
                    phase = Phase::Grant;
                    set_message("Verifying airport cache publication");
                }
                continue;
            }
            if (!outgoing.empty()) {
                Io io = flush_control(budget);
                if (io == Io::Again) break;
                if (io != Io::Data) return state;
                continue;
            }
            if (header_used == header_size && body_used == body.size()) {
                if (type == Type::Data) {
                    if (phase != Phase::Image) return fail("unexpected airport cache query data");
                    if (data_used < body.size()) {
                        size_t n = query.consume(body.data()+data_used,
                            std::min(budget, body.size()-data_used));
                        if (!n) return fail("invalid airport cache query record");
                        data_used += n; budget -= n;
                        continue;
                    }
                } else consume_frame();
                next_frame();
                continue;
            }
            uint8_t *dest;
            size_t needed;
            bool reading_header = header_used < header_size;
            if (reading_header) { dest = header+header_used; needed = header_size-header_used; }
            else { dest = body.data()+body_used; needed = body.size()-body_used; }
            size_t got;
            Io io = transport->read(dest, std::min(budget, needed), got);
            if (io == Io::Again) break;
            if (io == Io::Eof) {
                if (header_used || (phase != Phase::End && phase != Phase::Error))
                    return fail(phase == Phase::Begin && !header_used && seq_in == 1 ?
                        "airport cache helper failed START (missing or incompatible helper)" :
                        "truncated airport cache protocol");
                eof = true; break;
            }
            if (io != Io::Data || !got || got > budget || got > needed)
                return fail("airport cache result pipe failed");
            budget -= got;
            if (reading_header) {
                header_used += got;
                if (header_used == header_size) {
                    uint32_t length;
                    if (!parse_header(header, inv, seq_in, type, length) ||
                        phase == Phase::End || phase == Phase::Error)
                        return fail("invalid or trailing airport cache frame");
                    body.resize(length);
                }
            } else body_used += got;
        }
        if (!eof) return state;
        Exit exit = transport->exit();
        if (exit == Exit::Running) return state;
        if (phase == Phase::Error) {
            state = busy && exit == Exit::Busy ? BP_CACHE_BUSY : BP_CACHE_FAILED;
            transport->cancel();
            return state;
        }
        if (exit != Exit::Success) return fail("airport cache helper exited unsuccessfully");
        // All owner construction and validation completed before GRANT.
        bp_airport_catalog_t *catalog = adopter->release();
        if (!catalog) return fail("airport cache image adoption failed");
        transport->cancel();
        *result = catalog;
        state = BP_CACHE_READY;
        std::snprintf(message, sizeof(message), "Airport cache %s: %" PRIu32
            " airports, %" PRIu32 " ramps; prepare %" PRIu64 " ms, handoff %" PRIu64
            " ms, publication %" PRIu64 " ms, total %" PRIu64 " ms%s",
            fields.outcome == Outcome::Hit ? "HIT" : "built", fields.airports,
            fields.ramps, prepare_ms, handoff_ms, commit_ms, total_ms,
            absolute_warning ? "; absolute-airport-source-unsupported" : "");
        return state;
    }
};

extern "C" bp_airport_cache_service_t *bp_airport_cache_start(const char *root,
    const char *plugin_binary, int force) {
    std::unique_ptr<bp_airport_cache_service> s;
    try {
        s.reset(new bp_airport_cache_service);
        if (!root || !*root || std::strlen(root) > max_path || !plugin_binary ||
            !*plugin_binary || std::strlen(plugin_binary) > max_path || last_epoch == UINT64_MAX) {
            s->fail("invalid airport cache startup arguments"); return s.release();
        }
        s->inv.epoch = ++last_epoch;
        s->force = force != 0;
        std::string error;
        if (!random_nonce(s->inv, error) ||
            !(s->transport = spawn(plugin_binary, root, s->force, s->inv, error))) {
            s->fail(error.c_str()); return s.release();
        }
        s->control(Type::Start, start_body());
        // Let the worker discover sources during simulator startup. A pending
        // or partial nonblocking write resumes on the first flight-loop poll.
        size_t budget = s->outgoing.size();
        s->flush_control(budget);
        return s.release();
    } catch (const std::exception &e) { if (s) s->fail(e.what()); }
    catch (...) { if (s) s->fail("airport cache startup failed"); }
    return s.release();
}

extern "C" bp_airport_cache_state_t bp_airport_cache_poll(bp_airport_cache_service_t *s,
    bp_airport_catalog_t **result) {
    if (result) *result = nullptr;
    if (!s) return BP_CACHE_FAILED;
    try { return s->poll(result); }
    catch (const std::exception &e) { return s->fail(e.what()); }
    catch (...) { return s->fail("airport cache transfer failed"); }
}

extern "C" const char *bp_airport_cache_message(const bp_airport_cache_service_t *s) {
    return s ? s->message : "airport cache service allocation failed";
}

extern "C" void bp_airport_cache_cancel(bp_airport_cache_service_t *s) {
    if (!s) return;
    s->state = BP_CACHE_STOPPED;
    s->set_message("Airport cache cancelled");
    if (s->transport) s->transport->cancel();
}

extern "C" int bp_airport_cache_retired(bp_airport_cache_service_t *s) {
    if (!s) return 1;
    if (s->state == BP_CACHE_PENDING) return 0;
    try { return !s->transport || s->transport->retired(); }
    catch (...) { return 0; }
}

extern "C" void bp_airport_cache_destroy(bp_airport_cache_service_t *s) { delete s; }
