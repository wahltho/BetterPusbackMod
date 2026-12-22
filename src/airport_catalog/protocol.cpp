/* CDDL-1.0; see the project's LICENSE. */
#include "protocol.hpp"
#include <algorithm>
#include <limits>
#include <stdexcept>

namespace bpapt { namespace wire {

void put16(Bytes &b, uint16_t v) {
    for (unsigned i = 0; i < 2; ++i) b.push_back(uint8_t(v >> (8 * i)));
}
void put32(Bytes &b, uint32_t v) {
    for (unsigned i = 0; i < 4; ++i) b.push_back(uint8_t(v >> (8 * i)));
}
void put64(Bytes &b, uint64_t v) {
    for (unsigned i = 0; i < 8; ++i) b.push_back(uint8_t(v >> (8 * i)));
}
uint16_t get16(const uint8_t *p) {
    return uint16_t(p[0]) | uint16_t(uint16_t(p[1]) << 8);
}
uint32_t get32(const uint8_t *p) {
    return uint32_t(get16(p)) | (uint32_t(get16(p + 2)) << 16);
}
uint64_t get64(const uint8_t *p) {
    return uint64_t(get32(p)) | (uint64_t(get32(p + 4)) << 32);
}
uint64_t hash_bytes(uint64_t h, const uint8_t *p, size_t n) {
    while (n--) { h ^= *p++; h *= UINT64_C(1099511628211); }
    return h;
}
uint64_t query_hash_seed() {
    static const char tag[] = "BPB query image v1";
    return hash_bytes(UINT64_C(14695981039346656037),
        reinterpret_cast<const uint8_t *>(tag), sizeof(tag) - 1);
}
std::string nonce_hex(const Invocation &inv) {
    std::string s;
    const char hex[] = "0123456789abcdef";
    for (uint8_t v : inv.nonce) { s += hex[v >> 4]; s += hex[v & 15]; }
    return s;
}
bool parse_invocation(const std::string &epoch, const std::string &nonce,
    Invocation &inv) {
    inv = Invocation();
    if (epoch.empty() || nonce.size() != 32 || epoch[0] == '0') return false;
    for (char c : epoch) {
        if (c < '0' || c > '9' || inv.epoch >
            (UINT64_MAX - unsigned(c - '0')) / 10) return false;
        inv.epoch = inv.epoch * 10 + unsigned(c - '0');
    }
    const std::string hex = "0123456789abcdef";
    for (size_t i = 0; i < inv.nonce.size(); ++i) {
        size_t a = hex.find(nonce[2*i]), b = hex.find(nonce[2*i+1]);
        if (a == std::string::npos || b == std::string::npos) return false;
        inv.nonce[i] = uint8_t(a * 16 + b);
    }
    return true;
}
bool valid_utf8(const uint8_t *p, size_t n) {
    for (size_t i = 0; i < n;) {
        uint32_t c = p[i++];
        if (c < 0x80) { if (!c) return false; continue; }
        unsigned more;
        uint32_t minimum;
        if ((c & 0xe0) == 0xc0) { more = 1; c &= 31; minimum = 0x80; }
        else if ((c & 0xf0) == 0xe0) { more = 2; c &= 15; minimum = 0x800; }
        else if ((c & 0xf8) == 0xf0) { more = 3; c &= 7; minimum = 0x10000; }
        else return false;
        if (more > n - i) return false;
        while (more--) {
            if ((p[i] & 0xc0) != 0x80) return false;
            c = (c << 6) | (p[i++] & 63);
        }
        if (c < minimum || c > 0x10ffff || (c >= 0xd800 && c <= 0xdfff))
            return false;
    }
    return true;
}
Bytes diagnostic(const std::string &s) {
    // Keep diagnostics bounded, printable and valid even for non-UTF8 paths.
    size_t n = std::min(s.size(), max_message);
    Bytes b(s.begin(), s.begin() + n);
    for (auto &c : b) if (c < 32 || c == 127) c = ' ';
    if (!valid_utf8(b.data(), b.size()))
        for (auto &c : b) if (c >= 128) c = '?';
    return b;
}
Bytes start_body() {
    Bytes b;
    put32(b, version);
    b.insert(b.end(), build_id, build_id + sizeof(build_id) - 1);
    return b;
}
bool valid_counts(uint32_t a, uint32_t r, uint64_t bytes) {
    return a <= max_airports && r <= max_ramps && (a || !r) &&
        bytes <= max_query && bytes == uint64_t(a)*airport_size +
        uint64_t(r)*ramp_size;
}
Bytes encode_receipt(const Receipt &r) {
    if (r.identity.empty() || r.identity.size() > max_path ||
        r.identity.find('\0') != std::string::npos ||
        !valid_counts(r.airports, r.ramps, r.bytes))
        throw std::runtime_error("invalid query receipt");
    Bytes b;
    put64(b, r.invocation.epoch);
    b.insert(b.end(), r.invocation.nonce.begin(), r.invocation.nonce.end());
    put32(b, schema); put32(b, policy);
    put32(b, sizeof(build_id)-1);
    b.insert(b.end(), build_id, build_id + sizeof(build_id)-1);
    put64(b, r.key); put64(b, r.persistent); put64(b, r.query);
    put64(b, r.bytes); put32(b, r.airports); put32(b, r.ramps);
    b.push_back(uint8_t(r.outcome));
    put32(b, uint32_t(r.identity.size()));
    b.insert(b.end(), r.identity.begin(), r.identity.end());
    return b;
}
bool decode_receipt(const Bytes &b, const Invocation &inv, Receipt &r) {
    constexpr size_t fixed = 36 + sizeof(build_id)-1 + 45;
    if (b.size() < fixed || b.size() > max_body || get64(b.data()) != inv.epoch ||
        !std::equal(inv.nonce.begin(), inv.nonce.end(), b.begin()+8) ||
        get32(b.data()+24) != schema || get32(b.data()+28) != policy ||
        get32(b.data()+32) != sizeof(build_id)-1 ||
        std::memcmp(b.data()+36, build_id, sizeof(build_id)-1)) return false;
    const uint8_t *p = b.data() + 36 + sizeof(build_id)-1;
    r.invocation = inv;
    r.key = get64(p); r.persistent = get64(p+8); r.query = get64(p+16);
    r.bytes = get64(p+24); r.airports = get32(p+32); r.ramps = get32(p+36);
    if (p[40] > 1) return false;
    r.outcome = Outcome(p[40]);
    uint32_t n = get32(p+41);
    if (!n || n > max_path || n != b.size()-fixed ||
        std::memchr(p+45, 0, n) || !valid_counts(r.airports, r.ramps, r.bytes))
        return false;
    r.identity.assign(reinterpret_cast<const char *>(p+45), n);
    return true;
}
Bytes frame(const Invocation &inv, uint32_t seq, Type type, const Bytes &b) {
    if (!seq || b.size() > max_body || (type == Type::Data && b.size() > max_data))
        throw std::runtime_error("invalid frame size or sequence");
    Bytes f{'B','P','B','Q'};
    f.reserve(header_size+b.size());
    put16(f, version); put16(f, uint16_t(type)); put64(f, inv.epoch);
    f.insert(f.end(), inv.nonce.begin(), inv.nonce.end());
    put32(f, uint32_t(b.size())); put32(f, seq);
    f.insert(f.end(), b.begin(), b.end());
    return f;
}
bool parse_header(const uint8_t *p, const Invocation &inv, uint32_t seq,
    Type &type, uint32_t &length) {
    if (std::memcmp(p, "BPBQ", 4) || get16(p+4) != version ||
        get64(p+8) != inv.epoch || std::memcmp(p+16, inv.nonce.data(), 16) ||
        !seq || get32(p+36) != seq) return false;
    uint16_t t = get16(p+6);
    if (t < uint16_t(Type::Start) || t > uint16_t(Type::Cancel)) return false;
    type = Type(t); length = get32(p+32);
    switch (type) {
    case Type::Start: return length == start_body().size();
    case Type::Progress: return length > 0 && length <= max_message;
    case Type::Error: return length > 1 && length <= max_message + 1;
    case Type::Data: return length > 0 && length <= max_data;
    case Type::End: return length == 16;
    case Type::Cancel: return !length;
    default: return length > 0 && length <= max_body;
    }
}
bool receipt_prefix(const Bytes &b, const Bytes &r, size_t suffix) {
    return b.size() == r.size()+suffix && std::equal(r.begin(), r.end(), b.begin());
}

} } // namespace bpapt::wire
