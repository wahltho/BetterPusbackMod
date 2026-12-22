/* CDDL-1.0; see the project's LICENSE. */
#include "airport_catalog/transport.hpp"
#include "airport_catalog/query_wire.hpp"
#include <algorithm>
#include <chrono>
#include <fstream>
#include <thread>
#include <unistd.h>

using namespace bpapt::wire;

// POSIX fault injection against the real parent transport and supervisor.
int main(int argc, char **argv) {
    if (argc > 1 && std::strcmp(argv[1], "--supervise") == 0) return supervise(argc, argv);
    std::vector<std::string> args(argv, argv+argc);
    Invocation inv;
    if (argc != 7 || !parse_invocation(args[4], args[5], inv) || !worker_endpoints(args)) return 1;
    std::string mode = args[2].substr(args[2].find_last_of('/')+1);
    auto receive = [&](Type expected, uint32_t seq, const Bytes &b) {
        Bytes actual(header_size+b.size());
        return worker_read(actual.data(), actual.size()) && actual == frame(inv, seq, expected, b);
    };
    if (!receive(Type::Start, 1, start_body())) return 1;
    uint32_t sequence = 1;
    auto send = [&](Type t, const Bytes &b) {
        Bytes f = frame(inv, sequence++, t, b);
        if (mode == "fragmented") {
            for (uint8_t c : f) {
                if (!worker_write(&c, 1)) return false;
                std::this_thread::sleep_for(std::chrono::microseconds(100));
            }
            return true;
        }
        return worker_write(f.data(), f.size());
    };
    Receipt r;
    r.invocation = inv; r.identity = args[2]; r.key = 12; r.persistent = 34;
    r.query = query_hash_seed();
    if (mode == "forced-hit") r.outcome = Outcome::Hit;
    Bytes data;
    if (mode == "split-data" || mode == "duplicate-ident") {
        bpapt::QueryImage image;
        bp_airport_view_t a{};
        std::strcpy(a.ident, "TEST"); std::strcpy(a.icao, "TEST");
        a.lat = 50; a.lon = 8; a.source_tile_lat = 50; a.source_tile_lon = 8;
        a.ramp_count = 1;
        bp_ramp_view_t ramp{};
        std::strcpy(ramp.name, "Gate 1");
        ramp.lat = 50; ramp.lon = 8; ramp.heading = 0;
        image.airports.push_back(a); image.ramps.push_back(ramp);
        if (mode == "duplicate-ident") {
            a.lat = 51; a.source_tile_lat = 51; a.first_ramp = 1; a.ramp_count = 0;
            image.airports.push_back(a);
        }
        QueryEncoder encoder(image);
        if (!encoder.next(data)) return 1;
        r.airports = uint32_t(image.airports.size()); r.ramps = uint32_t(image.ramps.size());
        r.bytes = data.size(); r.query = hash_bytes(r.query, data.data(), data.size());
    }
    if (mode == "digest") ++r.query;
    if (mode == "wrong-epoch") ++inv.epoch;
    if (mode == "wrong-nonce") ++inv.nonce[0];
    if (mode == "sequence") ++sequence;
    Bytes receipt = encode_receipt(r);
    if (mode == "overlong") {
        Bytes f = frame(inv, sequence, Type::Begin, receipt);
        f[32] = f[33] = f[34] = f[35] = 255;
        return worker_write(f.data(), f.size()) ? 0 : 1;
    }
    if (mode == "truncated") {
        Bytes f = frame(inv, sequence, Type::Begin, receipt);
        return worker_write(f.data(), f.size()-1) ? 0 : 1;
    }
    if (!send(Type::Begin, receipt)) return 1;
    for (size_t i = 0; i < data.size(); i += 7) {
        Bytes part(data.begin()+i, data.begin()+std::min(data.size(), i+7));
        if (!send(Type::Data, part)) return 1;
    }
    Bytes end; put64(end, r.bytes); put64(end, r.query);
    if (!send(Type::End, end)) return 1;
    if (mode == "prepared-mismatch") {
        Bytes bad = receipt; bad.back() ^= 1;
        return send(Type::Prepared, bad) ? 0 : 1;
    }
    Bytes done = receipt;
    for (unsigned i = 0; i < 4; ++i) put64(done, 0);
    if (mode == "premature-done") {
        Bytes both = frame(inv, sequence++, Type::Prepared, receipt);
        Bytes extra = frame(inv, sequence++, Type::Done, done);
        both.insert(both.end(), extra.begin(), extra.end());
        if (!worker_write(both.data(), both.size())) return 1;
        if (receive(Type::Grant, 2, receipt)) std::ofstream(args[2]+"/granted") << "grant";
        return 1;
    }
    if (!send(Type::Prepared, receipt) || !receive(Type::Grant, 2, receipt)) return 1;
    std::ofstream(args[2]+"/granted") << "grant";
    if (mode == "done-mismatch") done[36+sizeof(build_id)-1] ^= 1;
    if (!send(Type::Done, done)) return 1;
    if (mode == "trailing") { uint8_t c = 1; worker_write(&c, 1); }
    if (mode == "duplicate") send(Type::Done, done);
    if (mode == "early-eof" || mode == "early-eof-fail") close(4);
    if (mode == "delayed-exit" || mode == "early-eof" || mode == "early-eof-fail" ||
        mode == "postgrant" || mode == "async-postgrant")
        std::this_thread::sleep_for(std::chrono::milliseconds(
            mode.find("postgrant") != std::string::npos ? 10000 : 400));
    return mode == "bad-exit" || mode == "early-eof-fail" ? 1 : 0;
}
