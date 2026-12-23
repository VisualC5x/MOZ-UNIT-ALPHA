#pragma once
#include <cstddef>
#include <filesystem>
#include <string>

// a hidden child process we can pipe raw video into (Windows only)
namespace moz {
    class Process {
        void* m_process = nullptr;
        void* m_stdin = nullptr;
    public:
        Process() = default;
        Process(Process const&) = delete;
        Process& operator=(Process const&) = delete;
        ~Process();
        bool start(std::wstring command, std::filesystem::path const& log, bool pipeInput);
        bool write(void const* data, std::size_t size);
        int finish();   // closes input, waits, returns the exit code (-1 on failure)
        void kill();
        void abort();   // ends the process but keeps the handles
        static std::filesystem::path findInPath(wchar_t const* exe);
        static bool supported();
    };
}
