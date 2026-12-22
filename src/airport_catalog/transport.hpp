/* CDDL-1.0; see the project's LICENSE. */
#ifndef BP_AIRPORT_TRANSPORT_HPP
#define BP_AIRPORT_TRANSPORT_HPP
#include "protocol.hpp"
#include <memory>

namespace bpapt { namespace wire {

enum class Io { Data, Again, Eof, Error };
enum class Exit { Running, Success, Busy, Failure, Lost };
class Transport {
public:
    virtual ~Transport() {}
    virtual Io read(uint8_t *, size_t, size_t &received) = 0;
    virtual Io write(const uint8_t *, size_t, size_t &sent) = 0;
    virtual Exit exit() = 0;
    // Nonblocking cancellation. Destructor finishes platform-specific cleanup.
    virtual void cancel() noexcept = 0;
    virtual bool retired() = 0;
};

bool random_nonce(Invocation &, std::string &error);
std::unique_ptr<Transport> spawn(const std::string &plugin_binary,
    const std::string &root, bool force, const Invocation &, std::string &error);

// Worker-side endpoints are intentionally blocking. They are never used by
// the parent service. Supervisor has no access to protocol control reads.
bool worker_endpoints(const std::vector<std::string> &args);
bool worker_read(uint8_t *, size_t);
bool worker_write(const uint8_t *, size_t);
bool worker_control_quiet();
int supervise(int argc, char **argv);

} } // namespace bpapt::wire
#endif
