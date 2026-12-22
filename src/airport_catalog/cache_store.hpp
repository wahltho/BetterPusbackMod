/* CDDL-1.0; see the project's LICENSE. */
#ifndef BP_AIRPORT_CACHE_STORE_HPP
#define BP_AIRPORT_CACHE_STORE_HPP

#include "catalog_types.hpp"
#include <memory>

namespace bpapt {

typedef bool (*Authorize)(void *user);

// Worker-side transaction. Prepare acquires a nonblocking writer lock,
// validates/reuses the prior file and creates a private candidate on MISS.
// Publish revalidates the input plan, then calls the mandatory nonblocking
// authorization callback immediately before publication (including HIT).
// Hold the transaction through DONE: destruction releases the writer lock.
// Destruction without publication also drops the candidate.
class CacheTransaction {
public:
    virtual ~CacheTransaction() {}
    virtual const QueryImage &image() const = 0;
    virtual uint64_t key() const = 0;
    virtual uint64_t persistent_digest() const = 0;
    virtual const std::string &identity() const = 0;
    virtual bool hit() const = 0;
    virtual bool publish(Authorize authorize, void *user, std::string &error) = 0;
};

typedef void (*Progress)(const char *message, void *user);
std::unique_ptr<CacheTransaction> prepare_cache(const std::string &root,
    bool force, Progress progress, void *user, std::string &error);

} // namespace bpapt
#endif
