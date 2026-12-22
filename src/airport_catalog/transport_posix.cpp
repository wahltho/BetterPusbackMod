/* CDDL-1.0; see the project's LICENSE. */
#ifndef _WIN32
#include "transport.hpp"
#include <algorithm>
#include <cerrno>
#include <csignal>
#include <cstdlib>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
#ifdef __linux__
#include <dlfcn.h>
#include <sys/resource.h>
#include <sys/random.h>
#endif

extern char **environ;

namespace bpapt { namespace wire {
namespace {
constexpr int control_fd = 3, result_fd = 4, life_fd = 5;

struct Fd {
    int fd = -1;
    ~Fd() { reset(); }
    Fd() = default;
    Fd(const Fd &) = delete;
    Fd &operator=(const Fd &) = delete;
    void reset() { if (fd >= 0) { close(fd); fd = -1; } }
    int release() { int old = fd; fd = -1; return old; }
};

bool pipe_pair(Fd &r, Fd &w) {
    int fds[2];
#ifdef __linux__
    if (pipe2(fds, O_CLOEXEC)) return false;
#else
    if (pipe(fds)) return false;
    if (fcntl(fds[0], F_SETFD, FD_CLOEXEC) || fcntl(fds[1], F_SETFD, FD_CLOEXEC)) {
        close(fds[0]); close(fds[1]); return false;
    }
#endif
    r.fd = fds[0]; w.fd = fds[1];
    // Keep source descriptors distinct from the fixed child destinations.
    for (Fd *f : {&r, &w}) {
        int copy = fcntl(f->fd, F_DUPFD_CLOEXEC, life_fd+1);
        if (copy < 0) return false;
        f->reset(); f->fd = copy;
    }
    return true;
}
bool nonblocking(int fd) {
    int flags = fcntl(fd, F_GETFL);
    return flags >= 0 && !fcntl(fd, F_SETFL, flags | O_NONBLOCK);
}

// Never change the simulator's signal dispositions or consume a SIGPIPE
// already pending for the calling thread.
ssize_t safe_write(int fd, const uint8_t *p, size_t n) {
    sigset_t set, old, pending;
    sigemptyset(&set); sigaddset(&set, SIGPIPE);
    int rc = pthread_sigmask(SIG_BLOCK, &set, &old);
    if (rc) { errno = rc; return -1; }
    if (sigpending(&pending)) {
        int error = errno; pthread_sigmask(SIG_SETMASK, &old, nullptr);
        errno = error; return -1;
    }
    bool was_pending = sigismember(&pending, SIGPIPE) == 1;
    ssize_t count = ::write(fd, p, n);
    int error = errno;
    if (count < 0 && error == EPIPE && !was_pending && !sigpending(&pending) &&
        sigismember(&pending, SIGPIPE) == 1) {
        int sig;
        sigwait(&set, &sig);
    }
    pthread_sigmask(SIG_SETMASK, &old, nullptr);
    errno = error;
    return count;
}

class PosixTransport final : public Transport {
public:
    Fd control, result, life;
    pid_t pid = -1;
    ~PosixTransport() override {
        cancel();
        const auto deadline = Clock::now() + std::chrono::milliseconds(200);
        while (exit() == Exit::Running && Clock::now() < deadline)
            poll(nullptr, 0, 2);
        if (pid > 0) {
            // The unreaped direct child reserves the group identity.
            kill(-pid, SIGKILL);
            int status;
            while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {}
            pid = -1;
        }
    }
    Io read(uint8_t *p, size_t n, size_t &got) override {
        got = 0;
        ssize_t v = ::read(result.fd, p, n);
        if (v > 0) { got = size_t(v); return Io::Data; }
        if (!v) return Io::Eof;
        return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR ?
            Io::Again : Io::Error;
    }
    Io write(const uint8_t *p, size_t n, size_t &sent) override {
        sent = 0;
        ssize_t v = safe_write(control.fd, p, n);
        if (v > 0) { sent = size_t(v); return Io::Data; }
        if (v < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR))
            return Io::Again;
        return Io::Error;
    }
    Exit exit() override {
        if (pid <= 0) return status_;
        // Inspect before reaping: an unexpectedly killed supervisor may
        // leave a blocked worker alive with the result pipe still open.
        siginfo_t info{};
        if (waitid(P_PID, id_t(pid), &info, WEXITED | WNOHANG | WNOWAIT)) {
            if (errno == EINTR) return Exit::Running;
            if (errno == ECHILD) pid = -1; // No longer reserve this group ID.
            return status_ = Exit::Lost;
        }
        if (!info.si_pid) return Exit::Running;
        bool lost = info.si_code != CLD_EXITED;
        if (lost || (info.si_status != 0 && info.si_status != 2))
            kill(-pid, SIGKILL); // The exited, unreaped leader reserves the ID.
        int status = 0;
        pid_t rc = waitpid(pid, &status, WNOHANG);
        if (!rc || (rc < 0 && errno == EINTR)) return lost ? Exit::Lost : Exit::Running;
        status_ = Exit::Failure;
        if (lost || rc != pid) status_ = Exit::Lost;
        else if (WIFEXITED(status)) {
            if (WEXITSTATUS(status) == 0) status_ = Exit::Success;
            else if (WEXITSTATUS(status) == 2) status_ = Exit::Busy;
        }
        pid = -1;
        return status_;
    }
    void cancel() noexcept override { life.reset(); control.reset(); result.reset(); }
    bool retired() override { exit(); return pid <= 0; }
private:
    Exit status_ = Exit::Failure;
};

struct SpawnActions {
    posix_spawn_file_actions_t actions;
    bool ok = posix_spawn_file_actions_init(&actions) == 0;
    ~SpawnActions() { if (ok) posix_spawn_file_actions_destroy(&actions); }
};
struct SpawnAttrs {
    posix_spawnattr_t attrs;
    bool ok = posix_spawnattr_init(&attrs) == 0;
    ~SpawnAttrs() { if (ok) posix_spawnattr_destroy(&attrs); }
};

bool allowlist(posix_spawn_file_actions_t &actions) {
#ifdef __APPLE__
    // POSIX_SPAWN_CLOEXEC_DEFAULT in the spawn attributes handles all other FDs.
    (void)actions;
    return true;
#elif defined(__linux__)
    // Resolve at runtime so builds on the pinned older glibc still work on
    // modern Linux. Older runtimes can use a bounded exhaustive close list.
    using CloseFrom = int (*)(posix_spawn_file_actions_t *, int);
    auto closefrom = reinterpret_cast<CloseFrom>(dlsym(RTLD_DEFAULT,
        "posix_spawn_file_actions_addclosefrom_np"));
    if (closefrom) return closefrom(&actions, life_fd+1) == 0;
    struct rlimit limits{};
    if (getrlimit(RLIMIT_NOFILE, &limits) || limits.rlim_cur != limits.rlim_max ||
        limits.rlim_max > 65536) return false;
    for (int fd = life_fd+1; fd < int(limits.rlim_max); ++fd)
        if (posix_spawn_file_actions_addclose(&actions, fd)) return false;
    return true;
#else
    (void)actions;
    return false;
#endif
}
} // namespace

bool random_nonce(Invocation &inv, std::string &error) {
#ifdef __APPLE__
    (void)error;
    arc4random_buf(inv.nonce.data(), inv.nonce.size());
    return true;
#else
    if (getentropy(inv.nonce.data(), inv.nonce.size()) == 0) return true;
    error = "airport cache OS nonce generation failed";
    return false;
#endif
}

std::unique_ptr<Transport> spawn(const std::string &plugin, const std::string &root,
    bool force, const Invocation &inv, std::string &error) {
    if (plugin.empty() || plugin[0] != '/' || plugin.back() == '/') {
        error = "airport cache requires absolute plugin binary path"; return nullptr;
    }
    std::string path = plugin.substr(0, plugin.rfind('/')+1) + "bpb-airport-cache";
    std::unique_ptr<PosixTransport> t(new PosixTransport);
    Fd cr, rw, lr;
    if (!pipe_pair(cr, t->control) || !pipe_pair(t->result, rw) ||
        !pipe_pair(lr, t->life) || !nonblocking(t->control.fd) ||
        !nonblocking(t->result.fd)) {
        error = "airport cache pipe setup failed"; return nullptr;
    }
    SpawnActions a; SpawnAttrs attr;
    if (!a.ok || !attr.ok) { error = "airport cache spawn setup failed"; return nullptr; }
    auto &actions = a.actions;
    short flags = POSIX_SPAWN_SETPGROUP | POSIX_SPAWN_SETSIGMASK | POSIX_SPAWN_SETSIGDEF;
#ifdef __APPLE__
    flags |= POSIX_SPAWN_CLOEXEC_DEFAULT;
#endif
    sigset_t empty, defaults;
    sigemptyset(&empty); sigemptyset(&defaults);
    sigaddset(&defaults, SIGTERM); sigaddset(&defaults, SIGPIPE); sigaddset(&defaults, SIGCHLD);
    if (posix_spawnattr_setflags(&attr.attrs, flags) ||
        posix_spawnattr_setpgroup(&attr.attrs, 0) ||
        posix_spawnattr_setsigmask(&attr.attrs, &empty) ||
        posix_spawnattr_setsigdefault(&attr.attrs, &defaults) ||
        posix_spawn_file_actions_addopen(&actions, 0, "/dev/null", O_RDONLY, 0) ||
        posix_spawn_file_actions_addopen(&actions, 1, "/dev/null", O_WRONLY, 0) ||
        posix_spawn_file_actions_addopen(&actions, 2, "/dev/null", O_WRONLY, 0) ||
        posix_spawn_file_actions_adddup2(&actions, cr.fd, control_fd) ||
        posix_spawn_file_actions_adddup2(&actions, rw.fd, result_fd) ||
        posix_spawn_file_actions_adddup2(&actions, lr.fd, life_fd) || !allowlist(actions)) {
        error = "airport cache cannot establish safe descriptor allowlist"; return nullptr;
    }
    std::vector<std::string> args{path, "--supervise", root, force ? "1" : "0",
        std::to_string(inv.epoch), nonce_hex(inv), build_id};
    std::vector<char *> argv;
    for (auto &s : args) argv.push_back(&s[0]);
    argv.push_back(nullptr);
    pid_t pid = -1;
    int rc = posix_spawn(&pid, path.c_str(), &actions, &attr.attrs, argv.data(), environ);
    if (rc) { error = "airport cache helper spawn failed: " + std::to_string(rc); return nullptr; }
    t->pid = pid;
    return std::unique_ptr<Transport>(t.release());
}

bool worker_endpoints(const std::vector<std::string> &args) {
    return args.size() == 7 && fcntl(control_fd, F_SETFD, FD_CLOEXEC) == 0 &&
        fcntl(result_fd, F_SETFD, FD_CLOEXEC) == 0;
}
bool worker_read(uint8_t *p, size_t n) {
    while (n) {
        ssize_t count = ::read(control_fd, p, n);
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0) return false;
        p += count; n -= size_t(count);
    }
    return true;
}
bool worker_write(const uint8_t *p, size_t n) {
    while (n) {
        ssize_t count = safe_write(result_fd, p, n);
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0) return false;
        p += count; n -= size_t(count);
    }
    return true;
}
bool worker_control_quiet() {
    struct pollfd fd{control_fd, POLLIN, 0};
    int rc;
    do { rc = poll(&fd, 1, 0); } while (rc < 0 && errno == EINTR);
    return rc == 0;
}

int supervise(int argc, char **argv) {
    if (argc != 7 || fcntl(life_fd, F_SETFD, FD_CLOEXEC)) return 1;
    // Avoid starting the builder at all if the parent is already gone.
    struct pollfd live{life_fd, POLLIN, 0};
    if (poll(&live, 1, 0) != 0) return 1;
    pid_t worker = fork();
    if (worker < 0) return 1;
    if (!worker) {
        close(life_fd);
        argv[1] = const_cast<char *>("--worker");
        execv(argv[0], argv);
        _exit(1);
    }
    close(control_fd); close(result_fd);
    bool cancelling = false, killed = false;
    Clock::time_point deadline;
    for (;;) {
        int status = 0;
        pid_t rc = waitpid(worker, &status, WNOHANG);
        if (rc == worker) return !cancelling && WIFEXITED(status) ?
            (WEXITSTATUS(status) == 0 ? 0 : WEXITSTATUS(status) == 2 ? 2 : 1) : 1;
        if (rc < 0 && errno != EINTR) return 1;
        if (!cancelling) {
            int ready = poll(&live, 1, 5);
            if (ready > 0 || (ready < 0 && errno != EINTR)) {
                cancelling = true;
                kill(worker, SIGTERM);
                deadline = Clock::now()+std::chrono::milliseconds(100);
            }
        } else {
            if (Clock::now() >= deadline) {
                if (killed) return 1; // Kernel-pending worker will be system-reaped.
                kill(worker, SIGKILL); killed = true;
                deadline = Clock::now()+std::chrono::milliseconds(100);
            }
            poll(nullptr, 0, 2);
        }
    }
}

} } // namespace bpapt::wire
#endif
