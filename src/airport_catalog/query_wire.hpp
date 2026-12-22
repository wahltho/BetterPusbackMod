/* CDDL-1.0; see the project's LICENSE. */
#ifndef BP_AIRPORT_QUERY_WIRE_HPP
#define BP_AIRPORT_QUERY_WIRE_HPP
#include "catalog_types.hpp"
#include "protocol.hpp"
#include <memory>

namespace bpapt { namespace wire {

class QueryEncoder {
public:
    explicit QueryEncoder(const QueryImage &image) : image_(image) {}
    // Append complete records to a bounded output frame; false at EOF.
    bool next(Bytes &);
private:
    const QueryImage &image_;
    size_t airport_ = 0, ramp_ = 0;
};

class QueryDecoder {
public:
    void begin(const Receipt &);
    // Consume no more than one record. Supports records split across frames.
    size_t consume(const uint8_t *, size_t);
    bool complete() const;
    QueryImage take() { return std::move(image_); }
private:
    void record();
    Receipt receipt_;
    QueryImage image_;
    bool unique_ident(uint64_t);
    // At most 100,000 identifiers. Allocate zeroed 4 KiB pages lazily,
    // rather than bulk-initializing or freeing 100,000 tree nodes.
    using IdentPage = std::array<uint64_t, 512>;
    std::array<std::unique_ptr<IdentPage>, 512> idents_;
    uint8_t record_[ramp_size]{};
    size_t pending_ = 0;
    uint32_t next_ramp_ = 0;
    uint64_t bytes_ = 0, hash_ = 0;
};

} } // namespace bpapt::wire
#endif
