// SPDX-License-Identifier: GPL-2.0-only
#include "pcm-process.h"

#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <thread>

namespace pc98 {
namespace {
constexpr int bytesPerFrame = 4;
constexpr auto rendererTimeout = std::chrono::seconds(15);
constexpr auto pollingInterval = std::chrono::milliseconds(5);

struct Handle {
    HANDLE value = nullptr;
    ~Handle() { if (valid()) CloseHandle(value); }
    bool valid() const { return value && value != INVALID_HANDLE_VALUE; }
    HANDLE release() { const auto h = value; value = nullptr; return h; }
};

std::wstring wide(const std::string &value)
{
    return std::filesystem::u8path(value).wstring();
}

// Quote arguments according to the Windows C runtime's argv rules.
std::wstring quote(const std::wstring &arg)
{
    std::wstring result = L"\"";
    size_t slashes = 0;
    for (wchar_t ch : arg) {
        if (ch == L'\\') { ++slashes; continue; }
        result.append(ch == L'"' ? 2 * slashes + 1 : slashes, L'\\');
        slashes = 0;
        result += ch;
    }
    result.append(2 * slashes, L'\\');
    return result + L"\"";
}
}

PcmProcess::~PcmProcess() { close(); }

bool PcmProcess::start(const std::string &program, const std::vector<std::string> &arguments,
                       const std::string &directory, bool debug)
{
    close();
    if (directory.empty()) return false;
    try {
        wchar_t name[MAX_PATH]{};
        if (!GetTempFileNameW(wide(directory).c_str(), L"qmp", 0, name)) return false;
        constexpr DWORD share = FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE;
        Handle reader{CreateFileW(name, GENERIC_READ, share, nullptr, OPEN_EXISTING,
                                  FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, nullptr)};
        if (!reader.valid()) { DeleteFileW(name); return false; }
        SECURITY_ATTRIBUTES inherit{sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE};
        // Separate file positions for the renderer and decoder.
        Handle writer{CreateFileW(name, GENERIC_WRITE, share, &inherit, OPEN_EXISTING,
                                  FILE_ATTRIBUTE_TEMPORARY, nullptr)};
        Handle nullIn{CreateFileW(L"NUL", GENERIC_READ, share, &inherit, OPEN_EXISTING, 0, nullptr)};
        Handle nullErr{CreateFileW(L"NUL", GENERIC_WRITE, share, &inherit, OPEN_EXISTING, 0, nullptr)};
        if (!writer.valid() || !nullIn.valid() || !nullErr.valid()) return false;
        Handle diagnostic;
        if (debug) {
            const auto err = GetStdHandle(STD_ERROR_HANDLE);
            if (err && err != INVALID_HANDLE_VALUE)
                DuplicateHandle(GetCurrentProcess(), err, GetCurrentProcess(), &diagnostic.value,
                                0, TRUE, DUPLICATE_SAME_ACCESS);
        }
        const auto stderrHandle = diagnostic.valid() ? diagnostic.value : nullErr.value;
        HANDLE handles[] = {nullIn.value, writer.value, stderrHandle};

        const auto executable = wide(program);
        auto command = quote(executable);
        for (const auto &arg : arguments) command += L" " + quote(wide(arg));
        SIZE_T bytes = 0;
        InitializeProcThreadAttributeList(nullptr, 1, 0, &bytes);
        std::vector<unsigned char> storage(bytes);
        auto *attrs = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(storage.data());
        if (!InitializeProcThreadAttributeList(attrs, 1, 0, &bytes)) return false;
        STARTUPINFOEXW startup{};
        startup.StartupInfo.cb = sizeof startup;
        startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
        startup.StartupInfo.hStdInput = nullIn.value;
        startup.StartupInfo.hStdOutput = writer.value;
        startup.StartupInfo.hStdError = stderrHandle;
        startup.lpAttributeList = attrs;
        PROCESS_INFORMATION child{};
        const bool ok =
            UpdateProcThreadAttribute(attrs, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, handles,
                                      sizeof handles, nullptr, nullptr) &&
            CreateProcessW(executable.c_str(), command.data(), nullptr, nullptr, TRUE,
                           EXTENDED_STARTUPINFO_PRESENT | CREATE_NO_WINDOW, nullptr, nullptr,
                           &startup.StartupInfo, &child);
        DeleteProcThreadAttributeList(attrs);
        if (!ok) return false;
        CloseHandle(child.hThread);
        m_process = child.hProcess;
        m_file = reader.release();
        return true;
    } catch (...) { return false; }
}

bool PcmProcess::seek(std::int64_t byteOffset)
{
    if (!m_file || byteOffset < 0 || byteOffset % bytesPerFrame) return false;
    m_position = byteOffset;
    return true;
}

void PcmProcess::updateChild()
{
    if (!m_process || WaitForSingleObject(m_process, 0) == WAIT_TIMEOUT) return;
    DWORD code = 1;
    m_success = GetExitCodeProcess(m_process, &code) && code == 0;
    CloseHandle(m_process);
    m_process = nullptr;
}

void PcmProcess::stopChild()
{
    if (!m_process) return;
    if (WaitForSingleObject(m_process, 0) == WAIT_TIMEOUT) {
        TerminateProcess(m_process, 1);
        WaitForSingleObject(m_process, 5000);
    }
    CloseHandle(m_process);
    m_process = nullptr;
}

std::int64_t PcmProcess::read(unsigned char *destination, std::int64_t size)
{
    if (!m_file || !destination || size < 0 || size % bytesPerFrame) return -1;
    if (!size) return 0;
    using Clock = std::chrono::steady_clock;
    auto deadline = Clock::now() + rendererTimeout;
    std::int64_t received = 0, previousSize = -1;
    while (received < size) {
        updateChild();
        LARGE_INTEGER length{};
        if (!GetFileSizeEx(m_file, &length)) {
            close();
            return received ? received : -1;
        }
        const std::int64_t written = length.QuadPart;
        if (written > previousSize) {
            previousSize = written;
            deadline = Clock::now() + rendererTimeout;
        }
        const auto available = written > m_position
            ? ((written - m_position) / bytesPerFrame) * bytesPerFrame : 0;
        if (available > 0) {
            const auto requested = std::min({size - received, available, std::int64_t(1 << 20)});
            LARGE_INTEGER offset{};
            offset.QuadPart = m_position;
            DWORD count = 0;
            if (!SetFilePointerEx(m_file, offset, nullptr, FILE_BEGIN) ||
                !ReadFile(m_file, destination + received, DWORD(requested), &count, nullptr) ||
                !count || count % bytesPerFrame) {
                close();
                return received ? received : -1;
            }
            received += count;
            m_position += count;
        } else if (!m_process) {
            if (written % bytesPerFrame) m_success = false;
            return received ? received : (m_success ? 0 : -1);
        } else {
            if (Clock::now() >= deadline) {
                close();
                return received ? received : -1;
            }
            std::this_thread::sleep_for(pollingInterval);
        }
    }
    return received;
}

void PcmProcess::close()
{
    stopChild();
    if (m_file) CloseHandle(m_file);
    m_file = nullptr;
    m_position = 0;
    m_success = false;
}
}
