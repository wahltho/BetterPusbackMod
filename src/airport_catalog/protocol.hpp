/* CDDL-1.0; see the project's LICENSE. */
#ifndef BP_AIRPORT_PROTOCOL_HPP
#define BP_AIRPORT_PROTOCOL_HPP

#include <array>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#ifndef BP_AIRPORT_CACHE_BUILD_ID
#error Define BP_AIRPORT_CACHE_BUILD_ID identically for the helper and plugin
#endif

namespace bpapt {
namespace wire {

using Bytes = std::vector<uint8_t>;
using Clock = std::chrono::steady_clock;
constexpr uint32_t version = 1, schema = 1, policy = 1;
constexpr size_t header_size = 40, max_data = 65536, max_path = 65536;
constexpr size_t max_body = max_path + 512, max_message = 1024;
constexpr uint64_t max_query = 128ULL * 1024 * 1024;
constexpr uint32_t max_airports = 100000, max_ramps = 2000000;
constexpr size_t airport_size = 52, ramp_size = 56;
constexpr char build_id[] = BP_AIRPORT_CACHE_BUILD_ID;
static_assert(sizeof(build_id) > 1 && sizeof(build_id) <= 257,
    "invalid airport cache build identity");

enum class Type : uint16_t {
    Start = 1, Progress, Error, Begin, Data, End, Prepared, Grant, Done, Cancel
};
enum class Outcome : uint8_t { Miss = 0, Hit = 1 };
enum class ErrorCode : uint8_t { Failed = 0, Busy = 1 };

struct Invocation {
    uint64_t epoch = 0;
    std::array<uint8_t, 16> nonce{};
};

struct Receipt {
    Invocation invocation;
    std::string identity;
    uint64_t key = 0, persistent = 0, query = 0, bytes = 0;
    uint32_t airports = 0, ramps = 0;
    Outcome outcome = Outcome::Miss;
};

void put16(Bytes &, uint16_t);
void put32(Bytes &, uint32_t);
void put64(Bytes &, uint64_t);
uint16_t get16(const uint8_t *);
uint32_t get32(const uint8_t *);
uint64_t get64(const uint8_t *);
uint64_t hash_bytes(uint64_t, const uint8_t *, size_t);
uint64_t query_hash_seed();
std::string nonce_hex(const Invocation &);
bool parse_invocation(const std::string &, const std::string &, Invocation &);
bool valid_utf8(const uint8_t *, size_t);
Bytes diagnostic(const std::string &);
Bytes start_body();
Bytes encode_receipt(const Receipt &);
bool decode_receipt(const Bytes &, const Invocation &, Receipt &);
bool valid_counts(uint32_t, uint32_t, uint64_t);

// Every direction has an independent, strictly increasing sequence.
Bytes frame(const Invocation &, uint32_t sequence, Type, const Bytes &);
bool parse_header(const uint8_t *, const Invocation &, uint32_t sequence,
    Type &, uint32_t &length);
bool receipt_prefix(const Bytes &, const Bytes &receipt, size_t suffix);

} // namespace wire
} // namespace bpapt
#endif
