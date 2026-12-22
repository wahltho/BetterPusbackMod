/* CDDL-1.0; see the project's LICENSE. */
#include "query_wire.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace bpapt { namespace wire {
namespace {

static_assert(sizeof(double) == 8 && std::numeric_limits<double>::is_iec559,
    "query protocol requires IEEE binary64");
void put_double(Bytes &b, double d) {
    uint64_t v;
    std::memcpy(&v, &d, 8);
    put64(b, v);
}
double get_double(const uint8_t *p) {
    uint64_t v = get64(p);
    double d;
    std::memcpy(&d, &v, 8);
    return d;
}
void put_name(Bytes &b, const char *s, size_t n) {
    auto end = static_cast<const char *>(std::memchr(s, 0, n));
    if (!end) throw std::runtime_error("unterminated query name");
    b.insert(b.end(), s, end);
    b.insert(b.end(), n - size_t(end-s), 0);
}
void get_name(char *s, const uint8_t *p, size_t n, bool empty_ok) {
    auto end = static_cast<const uint8_t *>(std::memchr(p, 0, n));
    if (!end || (!empty_ok && end == p) ||
        std::any_of(end, p+n, [](uint8_t c){ return c != 0; }))
        throw std::runtime_error("invalid query name");
    std::memcpy(s, p, n);
}
bool bounded(double x, double lo, double hi) { return x >= lo && x <= hi; }
bool uppercase(const char *s) {
    for (; *s; ++s) if (*s >= 'a' && *s <= 'z') return false;
    return true;
}
int16_t tile(const uint8_t *p) {
    int32_t v = get16(p);
    return int16_t(v < 32768 ? v : v - 65536);
}
bool tile_matches(double pos, int16_t raw, int limit) {
    return raw >= -limit && raw <= limit && pos >= raw && pos <= raw + 1.0;
}
bool airport_before(const bp_airport_view_t &a, const bp_airport_view_t &b) {
    if (a.source_tile_lat != b.source_tile_lat) return a.source_tile_lat < b.source_tile_lat;
    if (a.source_tile_lon != b.source_tile_lon) return a.source_tile_lon < b.source_tile_lon;
    return std::strcmp(a.ident, b.ident) < 0;
}

} // namespace

bool QueryEncoder::next(Bytes &b) {
    b.clear();
    while (airport_ < image_.airports.size() && b.size()+airport_size <= max_data) {
        const auto &a = image_.airports[airport_++];
        put_name(b, a.ident, sizeof(a.ident)); put_name(b, a.icao, sizeof(a.icao));
        put_double(b, a.lat); put_double(b, a.lon); put_double(b, a.elev_ft);
        put32(b, a.first_ramp); put32(b, a.ramp_count);
        put16(b, uint16_t(a.source_tile_lat)); put16(b, uint16_t(a.source_tile_lon));
    }
    while (airport_ == image_.airports.size() && ramp_ < image_.ramps.size() &&
        b.size()+ramp_size <= max_data) {
        const auto &r = image_.ramps[ramp_++];
        put_name(b, r.name, sizeof(r.name));
        put_double(b, r.lat); put_double(b, r.lon); put_double(b, r.heading);
    }
    return !b.empty();
}

void QueryDecoder::begin(const Receipt &r) {
    if (!valid_counts(r.airports, r.ramps, r.bytes))
        throw std::runtime_error("query count or size limit exceeded");
    receipt_ = r;
    // Reserve without value-initializing the whole image. Records are filled
    // incrementally and no vector growth copies already accepted records.
    image_.airports.reserve(r.airports);
    image_.ramps.reserve(r.ramps);
    hash_ = query_hash_seed();
}
bool QueryDecoder::unique_ident(uint64_t key) {
    uint64_t h = key;
    h ^= h >> 30; h *= UINT64_C(0xbf58476d1ce4e5b9);
    h ^= h >> 27; h *= UINT64_C(0x94d049bb133111eb);
    h ^= h >> 31;
    constexpr size_t mask = 512*512-1;
    for (size_t i = 0; i < 1024; ++i) {
        size_t index = size_t(h+i) & mask;
        auto &page = idents_[index/512];
        if (!page) page.reset(new IdentPage{});
        uint64_t &slot = (*page)[index%512];
        if (slot == key) return false;
        if (!slot) { slot = key; return true; }
    }
    throw std::runtime_error("query identifier collision budget exceeded");
}
size_t QueryDecoder::consume(const uint8_t *p, size_t n) {
    if (n > receipt_.bytes - bytes_) throw std::runtime_error("excess query data");
    const size_t size = image_.airports.size() < receipt_.airports ?
        airport_size : ramp_size;
    size_t take = std::min(n, size-pending_);
    std::memcpy(record_+pending_, p, take);
    hash_ = hash_bytes(hash_, p, take);
    bytes_ += take;
    pending_ += take;
    if (pending_ == size) { record(); pending_ = 0; }
    return take;
}
void QueryDecoder::record() {
    const uint8_t *p = record_;
    if (image_.airports.size() < receipt_.airports) {
        bp_airport_view_t a{};
        get_name(a.ident, p, 8, false); get_name(a.icao, p+8, 8, true);
        a.lat = get_double(p+16); a.lon = get_double(p+24); a.elev_ft = get_double(p+32);
        a.first_ramp = get32(p+40); a.ramp_count = get32(p+44);
        a.source_tile_lat = tile(p+48); a.source_tile_lon = tile(p+50);
        if (!uppercase(a.ident) || !uppercase(a.icao) ||
            !bounded(a.lat, -90, 90) || !bounded(a.lon, -180, 180) ||
            !bounded(a.elev_ft, -2000, 30000) ||
            !tile_matches(a.lat, a.source_tile_lat, 90) ||
            !tile_matches(a.lon, a.source_tile_lon, 180) ||
            a.first_ramp != next_ramp_ || a.ramp_count > receipt_.ramps-next_ramp_ ||
            (!image_.airports.empty() && !airport_before(image_.airports.back(), a)) ||
            !unique_ident(get64(p)))
            throw std::runtime_error("invalid query airport/ramp range");
        next_ramp_ += a.ramp_count;
        image_.airports.push_back(a);
        return;
    }
    if (next_ramp_ != receipt_.ramps || image_.ramps.size() >= receipt_.ramps)
        throw std::runtime_error("invalid query ramp count");
    bp_ramp_view_t r{};
    get_name(r.name, p, 32, false);
    r.lat = get_double(p+32); r.lon = get_double(p+40); r.heading = get_double(p+48);
    uint32_t i = uint32_t(image_.ramps.size());
    auto owner = std::upper_bound(image_.airports.begin(), image_.airports.end(), i,
        [](uint32_t index, const bp_airport_view_t &a) { return index < a.first_ramp; });
    if (owner == image_.airports.begin()) throw std::runtime_error("orphan query ramp");
    --owner;
    if (i - owner->first_ramp >= owner->ramp_count ||
        !bounded(r.lat, -90, 90) || !bounded(r.lon, -180, 180) ||
        !(r.heading >= 0 && r.heading < 360) || (i != owner->first_ramp &&
        std::strcmp(image_.ramps.back().name, r.name) >= 0))
        throw std::runtime_error("invalid query ramp");
    image_.ramps.push_back(r);
}
bool QueryDecoder::complete() const {
    return bytes_ == receipt_.bytes && !pending_ && hash_ == receipt_.query &&
        image_.airports.size() == receipt_.airports &&
        image_.ramps.size() == receipt_.ramps && next_ramp_ == receipt_.ramps;
}

} } // namespace bpapt::wire
