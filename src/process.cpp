#include "process.hpp"
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

namespace moz {
    Process::~Process() { this->kill(); }
    bool Process::supported() { return true; }

    bool Process::start(std::wstring command, std::filesystem::path const& log, bool pipeInput) {
        SECURITY_ATTRIBUTES sa { sizeof(sa), nullptr, TRUE };
        HANDLE read = nullptr, write = nullptr;
        if (pipeInput) {
            if (!CreatePipe(&read, &write, &sa, 1 << 22)) return false;
            SetHandleInformation(write, HANDLE_FLAG_INHERIT, 0);
        }
        HANDLE out = CreateFileW(log.wstring().c_str(), GENERIC_WRITE, FILE_SHARE_READ, &sa,
            CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        STARTUPINFOW si {};
        si.cb = sizeof(si);
        si.dwFlags = STARTF_USESTDHANDLES;
        si.hStdInput = read;
        si.hStdOutput = out;
        si.hStdError = out;
        PROCESS_INFORMATION pi {};
        BOOL ok = CreateProcessW(nullptr, command.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi);
        if (read) CloseHandle(read);
        if (out != INVALID_HANDLE_VALUE) CloseHandle(out);
        if (!ok) {
            if (write) CloseHandle(write);
            return false;
        }
        CloseHandle(pi.hThread);
        m_process = pi.hProcess;
        m_stdin = write;
        return true;
    }

    bool Process::write(void const* data, std::size_t size) {
        auto bytes = static_cast<char const*>(data);
        while (size > 0) {
            DWORD done = 0;
            if (!m_stdin || !WriteFile(m_stdin, bytes, static_cast<DWORD>(size), &done, nullptr)) return false;
            bytes += done;
            size -= done;
        }
        return true;
    }

    int Process::finish() {
        if (m_stdin) { CloseHandle(m_stdin); m_stdin = nullptr; }
        if (!m_process) return -1;
        WaitForSingleObject(m_process, INFINITE);
        DWORD code = 1;
        GetExitCodeProcess(m_process, &code);
        CloseHandle(m_process);
        m_process = nullptr;
        return static_cast<int>(code);
    }

    void Process::abort() {
        if (m_process) TerminateProcess(m_process, 1);
    }

    void Process::kill() {
        this->abort();
        if (m_stdin) { CloseHandle(m_stdin); m_stdin = nullptr; }
        if (!m_process) return;
        TerminateProcess(m_process, 1);
        CloseHandle(m_process);
        m_process = nullptr;
    }

    std::filesystem::path Process::findInPath(wchar_t const* exe) {
        wchar_t buffer[MAX_PATH];
        DWORD n = SearchPathW(nullptr, exe, nullptr, MAX_PATH, buffer, nullptr);
        return (n > 0 && n < MAX_PATH) ? std::filesystem::path(buffer) : std::filesystem::path();
    }
}
#else
namespace moz {
    Process::~Process() = default;
    bool Process::supported() { return false; }
    bool Process::start(std::wstring, std::filesystem::path const&, bool) { return false; }
    bool Process::write(void const*, std::size_t) { return false; }
    int Process::finish() { return -1; }
    void Process::kill() {}
    void Process::abort() {}
    std::filesystem::path Process::findInPath(wchar_t const*) { return {}; }
}
#endif
