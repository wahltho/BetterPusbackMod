/* CDDL-1.0; see the project's LICENSE. */
#ifdef _WIN32
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <bcrypt.h>
#include "transport.hpp"
#include <algorithm>
#include <stdexcept>

namespace bpapt { namespace wire {
namespace {

struct Handle {
    HANDLE h = INVALID_HANDLE_VALUE;
    Handle() = default;
    Handle(const Handle &) = delete;
    Handle &operator=(const Handle &) = delete;
    ~Handle() { reset(); }
    bool valid() const { return h != INVALID_HANDLE_VALUE && h != nullptr; }
    void reset() { if (valid()) CloseHandle(h); h = INVALID_HANDLE_VALUE; }
};

std::wstring wide(const std::string &s) {
    if (s.empty()) return std::wstring();
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s.data(), int(s.size()), nullptr, 0);
    if (!n) throw std::runtime_error("invalid UTF-8 airport cache path");
    std::wstring w(size_t(n), L'\0');
    if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s.data(), int(s.size()), &w[0], n))
        throw std::runtime_error("airport cache path conversion failed");
    return w;
}
std::wstring quote(const std::wstring &s) {
    std::wstring q = L"\"";
    size_t slashes = 0;
    for (wchar_t c : s) {
        if (c == L'\\') { ++slashes; continue; }
        q.append(slashes * (c == L'"' ? 2 : 1), L'\\');
        slashes = 0;
        if (c == L'"') q += L'\\';
        q += c;
    }
    q.append(slashes*2, L'\\');
    return q + L'"';
}

// Parent endpoints are overlapped. Each outstanding operation owns its
// buffer/event until cancellation or normal completion is resolved.
class Pipe {
public:
    Handle pipe, event;
    OVERLAPPED ov{};
    std::array<uint8_t, max_body+header_size> buffer{};
    bool pending = false;
    size_t offset = 0, available = 0;
    ~Pipe() { cancel(); finish(); }
    bool create(const std::wstring &name, bool input, Handle &child) {
        pipe.h = CreateNamedPipeW(name.c_str(), (input ? PIPE_ACCESS_INBOUND :
            PIPE_ACCESS_OUTBOUND) | FILE_FLAG_OVERLAPPED | FILE_FLAG_FIRST_PIPE_INSTANCE,
            PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS,
            1, DWORD(max_data), DWORD(max_data), 0, nullptr);
        event.h = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        if (!pipe.valid() || !event.valid()) return false;
        ov.hEvent = event.h;
        SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
        // A pre-created, local, listening instance: CreateFile connects the
        // client immediately. No synchronous ConnectNamedPipe on the host.
        child.h = CreateFileW(name.c_str(), input ? GENERIC_WRITE : GENERIC_READ,
            0, &sa, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        return child.valid();
    }
    void cancel() noexcept { if (pending) CancelIoEx(pipe.h, &ov); }
    void finish() noexcept {
        if (pending) {
            DWORD ignored;
            GetOverlappedResult(pipe.h, &ov, &ignored, TRUE);
            pending = false;
        }
        pipe.reset();
    }
    bool try_finish() noexcept {
        if (pending) {
            DWORD ignored;
            if (!GetOverlappedResult(pipe.h, &ov, &ignored, FALSE) &&
                GetLastError() == ERROR_IO_INCOMPLETE) return false;
            pending = false;
        }
        pipe.reset();
        return true;
    }
    void reset_ov() {
        ov = OVERLAPPED{}; ov.hEvent = event.h; ResetEvent(event.h);
    }
    Io operation(bool input, size_t n, DWORD &count) {
        count = 0;
        BOOL ok;
        if (pending) {
            ok = GetOverlappedResult(pipe.h, &ov, &count, FALSE);
            if (!ok && GetLastError() == ERROR_IO_INCOMPLETE) return Io::Again;
            pending = false;
        } else {
            reset_ov();
            ok = input ? ReadFile(pipe.h, buffer.data(), DWORD(n), &count, &ov) :
                WriteFile(pipe.h, buffer.data(), DWORD(n), &count, &ov);
            if (!ok && GetLastError() == ERROR_IO_PENDING) {
                pending = true; return Io::Again;
            }
            // Use the completion's byte count even for an operation that
            // completed synchronously on an overlapped handle.
            if (ok) ok = GetOverlappedResult(pipe.h, &ov, &count, FALSE);
        }
        if (ok) return count ? Io::Data : (input ? Io::Eof : Io::Error);
        DWORD error = GetLastError();
        if (input && (error == ERROR_BROKEN_PIPE || error == ERROR_HANDLE_EOF ||
            error == ERROR_NO_DATA)) return Io::Eof;
        return Io::Error;
    }
    Io read(uint8_t *p, size_t n, size_t &got) {
        got = 0;
        if (!available) {
            DWORD count;
            Io io = operation(true, std::min(n, buffer.size()), count);
            if (io != Io::Data) return io;
            offset = 0; available = count;
        }
        got = std::min(n, available);
        std::memcpy(p, buffer.data()+offset, got);
        offset += got; available -= got;
        return Io::Data;
    }
    Io write(const uint8_t *p, size_t n, size_t &sent) {
        sent = 0;
        n = std::min(n, buffer.size());
        if (!pending) std::memcpy(buffer.data(), p, n);
        DWORD count;
        Io io = operation(false, n, count);
        if (io == Io::Data) sent = count;
        return io;
    }
};

class WinTransport final : public Transport {
public:
    Pipe control, result;
    Handle process, job;
    ~WinTransport() override { cancel(); }
    Io read(uint8_t *p, size_t n, size_t &got) override { return result.read(p,n,got); }
    Io write(const uint8_t *p, size_t n, size_t &sent) override { return control.write(p,n,sent); }
    Exit exit() override {
        if (!process.valid()) return Exit::Failure;
        DWORD wait = WaitForSingleObject(process.h, 0);
        if (wait == WAIT_TIMEOUT) return Exit::Running;
        DWORD code;
        if (wait != WAIT_OBJECT_0 || !GetExitCodeProcess(process.h, &code)) return Exit::Failure;
        return code == 0 ? Exit::Success : code == 2 ? Exit::Busy : Exit::Failure;
    }
    void cancel() noexcept override {
        control.cancel(); result.cancel();
        job.reset(); // Kill on close, including any descendants.
        // Idle endpoints can close immediately. Pending buffers remain
        // owned until the Pipe destructor resolves CancelIoEx completion.
        if (!control.pending) control.pipe.reset();
        if (!result.pending) result.pipe.reset();
    }
    bool retired() override {
        bool control_done = control.try_finish();
        bool result_done = result.try_finish();
        return control_done && result_done && exit() != Exit::Running;
    }
};
struct Attributes {
    std::vector<uint8_t> storage;
    LPPROC_THREAD_ATTRIBUTE_LIST list = nullptr;
    ~Attributes() { if (list) DeleteProcThreadAttributeList(list); }
    bool init(HANDLE (&handles)[2]) {
        SIZE_T n = 0;
        InitializeProcThreadAttributeList(nullptr, 1, 0, &n);
        if (!n) return false;
        storage.resize(n);
        auto p = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(storage.data());
        if (!InitializeProcThreadAttributeList(p, 1, 0, &n)) return false;
        list = p;
        return UpdateProcThreadAttribute(list, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
            handles, sizeof(handles), nullptr, nullptr) != FALSE;
    }
};
HANDLE worker_control = INVALID_HANDLE_VALUE, worker_result = INVALID_HANDLE_VALUE;
bool handle_arg(const std::string &s, HANDLE &h) {
    uint64_t value = 0;
    if (s.empty()) return false;
    for (char c : s) {
        if (c < '0' || c > '9' || value > (UINTPTR_MAX - unsigned(c-'0'))/10)
            return false;
        value = value*10 + unsigned(c-'0');
    }
    h = reinterpret_cast<HANDLE>(uintptr_t(value));
    return GetFileType(h) == FILE_TYPE_PIPE &&
        SetHandleInformation(h, HANDLE_FLAG_INHERIT, 0);
}

} // namespace

bool random_nonce(Invocation &inv, std::string &error) {
    if (BCryptGenRandom(nullptr, inv.nonce.data(), ULONG(inv.nonce.size()),
        BCRYPT_USE_SYSTEM_PREFERRED_RNG) >= 0) return true;
    error = "airport cache OS nonce generation failed"; return false;
}

std::unique_ptr<Transport> spawn(const std::string &plugin, const std::string &root,
    bool force, const Invocation &inv, std::string &error) {
    size_t pos = plugin.find_last_of("/\\");
    auto separator = [](char c) { return c == '/' || c == '\\'; };
    bool absolute = plugin.size() >= 3 && ((plugin[1] == ':' && separator(plugin[2])) ||
        (separator(plugin[0]) && separator(plugin[1])));
    if (!absolute || pos == std::string::npos || pos+1 == plugin.size()) {
        error = "airport cache requires absolute plugin binary path"; return nullptr;
    }
    std::wstring path = wide(plugin.substr(0,pos+1) + "bpb-airport-cache.exe");
    std::unique_ptr<WinTransport> t(new WinTransport);
    Handle cr, rw;
    std::wstring base = L"\\\\.\\pipe\\BPB-airport-" + wide(nonce_hex(inv));
    if (!t->control.create(base+L"-control", false, cr) ||
        !t->result.create(base+L"-result", true, rw)) {
        error = "airport cache overlapped pipe setup failed"; return nullptr;
    }
    t->job.h = CreateJobObjectW(nullptr, nullptr);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if (!t->job.valid() || !SetInformationJobObject(t->job.h,
        JobObjectExtendedLimitInformation, &limits, sizeof(limits))) {
        error = "airport cache kill-on-close job setup failed"; return nullptr;
    }
    HANDLE handles[2]{cr.h, rw.h};
    Attributes attrs;
    if (!attrs.init(handles)) {
        error = "airport cache handle allowlist setup failed"; return nullptr;
    }
    std::vector<std::wstring> args{path, L"--worker", wide(root), force ? L"1" : L"0",
        std::to_wstring(inv.epoch), wide(nonce_hex(inv)), wide(build_id),
        std::to_wstring(reinterpret_cast<uintptr_t>(cr.h)),
        std::to_wstring(reinterpret_cast<uintptr_t>(rw.h))};
    std::wstring cmd;
    for (const auto &arg : args) { if (!cmd.empty()) cmd += L' '; cmd += quote(arg); }
    STARTUPINFOEXW si{};
    si.StartupInfo.cb = sizeof(si); si.lpAttributeList = attrs.list;
    PROCESS_INFORMATION pi{};
    // The unsuspended child waits for START. Never inherit a control writer
    // or a job handle, so parent death during assignment closes the gate.
    if (!CreateProcessW(path.c_str(), &cmd[0], nullptr, nullptr, TRUE,
        EXTENDED_STARTUPINFO_PRESENT | CREATE_NO_WINDOW, nullptr, nullptr,
        &si.StartupInfo, &pi)) {
        error = "airport cache helper spawn failed: " + std::to_string(GetLastError());
        return nullptr;
    }
    t->process.h = pi.hProcess;
    CloseHandle(pi.hThread);
    cr.reset(); rw.reset();
    if (!AssignProcessToJobObject(t->job.h, t->process.h)) {
        t->cancel(); // EOF before START; fail closed even if termination fails.
        TerminateProcess(t->process.h, 1);
        error = "airport cache helper job assignment failed"; return nullptr;
    }
    return std::unique_ptr<Transport>(t.release());
}

bool worker_endpoints(const std::vector<std::string> &args) {
    return args.size() == 9 && handle_arg(args[7], worker_control) &&
        handle_arg(args[8], worker_result) && worker_control != worker_result;
}
bool worker_read(uint8_t *p, size_t n) {
    while (n) {
        DWORD got;
        if (!ReadFile(worker_control, p, DWORD(n), &got, nullptr) || !got) return false;
        p += got; n -= got;
    }
    return true;
}
bool worker_write(const uint8_t *p, size_t n) {
    while (n) {
        DWORD sent;
        if (!WriteFile(worker_result, p, DWORD(n), &sent, nullptr) || !sent) return false;
        p += sent; n -= sent;
    }
    return true;
}
bool worker_control_quiet() {
    DWORD available;
    return PeekNamedPipe(worker_control, nullptr, 0, nullptr, &available, nullptr) && !available;
}

} } // namespace bpapt::wire
#endif
