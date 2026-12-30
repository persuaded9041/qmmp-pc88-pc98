// SPDX-License-Identifier: GPL-2.0-only
#include "pcm-process.h"


#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <thread>
#include <fcntl.h>
#include <signal.h>
#include <spawn.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

extern char **environ;

namespace pc98 {
namespace {
constexpr int bytesPerFrame = 4; // Stereo signed 16-bit PCM.
constexpr auto rendererTimeout = std::chrono::seconds(15);
constexpr auto pollingInterval = std::chrono::milliseconds(5);

pid_t waitForChild(pid_t child, int &status, int options)
{
    pid_t result;
    do {
        result = ::waitpid(child, &status, options);
    } while (result < 0 && errno == EINTR);
    return result;
}

int openCache(const std::string &directory)
{
    if (directory.empty()) return -1;
    const auto name = directory + "/qmmp-pc88-pc98-XXXXXX";
    std::vector<char> path(name.begin(), name.end());
    path.push_back(0);
    int fd = ::mkostemp(path.data(), O_CLOEXEC);
    if (fd < 0) return -1;

    // Unlink before spawning the renderer: only open descriptors retain the
    // file, so a stopped track or interrupted player leaves nothing behind.
    if (::unlink(path.data()) != 0) {
        ::close(fd);
        return -1;
    }
    if (fd <= STDERR_FILENO) {
        const int duplicate = ::fcntl(fd, F_DUPFD_CLOEXEC, STDERR_FILENO + 1);
        ::close(fd);
        return duplicate;
    }
    return fd;
}
}

PcmProcess::~PcmProcess()
{
    close();
}

bool PcmProcess::start(const std::string &program, const std::vector<std::string> &arguments,
                       const std::string &directory, bool debug)
{
    close();
    const int fd = openCache(directory);
    if (fd < 0) return false;

    std::vector<std::string> encoded;
    encoded.reserve(arguments.size() + 1);
    encoded.push_back(program);
    encoded.insert(encoded.end(), arguments.begin(), arguments.end());

    std::vector<char *> argv;
    argv.reserve(encoded.size() + 1);
    for (auto &arg : encoded) argv.push_back(arg.data());
    argv.push_back(nullptr);

    posix_spawn_file_actions_t actions;
    if (posix_spawn_file_actions_init(&actions) != 0) {
        ::close(fd);
        return false;
    }

    int error = posix_spawn_file_actions_adddup2(&actions, fd, STDOUT_FILENO);
    if (!error) error = posix_spawn_file_actions_addclose(&actions, fd);
    if (!error) error = posix_spawn_file_actions_addopen(&actions, STDIN_FILENO, "/dev/null", O_RDONLY, 0);
    if (!error && !debug)
        error = posix_spawn_file_actions_addopen(&actions, STDERR_FILENO, "/dev/null", O_WRONLY, 0);

    pid_t child = -1;
    if (!error) error = posix_spawn(&child, program.c_str(), &actions, nullptr, argv.data(), environ);
    posix_spawn_file_actions_destroy(&actions);

    if (error) {
        ::close(fd);
        std::fprintf(stderr, "PC88/PC98: renderer spawn failed: %s\n", std::strerror(error));
        return false;
    }

    m_fd = fd;
    m_pid = child;
    return true;
}

bool PcmProcess::seek(std::int64_t byteOffset)
{
    if (m_fd < 0 || byteOffset < 0 || byteOffset % bytesPerFrame)
        return false;
    m_position = byteOffset;
    return true;
}

void PcmProcess::updateChild()
{
    if (m_pid <= 0) return;
    int status = 0;
    const auto pid = waitForChild(m_pid, status, WNOHANG);
    if (pid == 0) return;
    m_pid = -1;
    m_success = pid > 0 && WIFEXITED(status) && WEXITSTATUS(status) == 0;
    if (!m_success)
        std::fprintf(stderr, "PC88/PC98: renderer exited abnormally\n");
}

void PcmProcess::stopChild()
{
    if (m_pid > 0) {
        ::kill(m_pid, SIGKILL);
        int status = 0;
        waitForChild(m_pid, status, 0);
        m_pid = -1;
    }
}

std::int64_t PcmProcess::read(unsigned char *destination, std::int64_t size)
{
    if (m_fd < 0 || !destination || size < 0 || size % bytesPerFrame)
        return -1;
    if (!size) return 0;

    using Clock = std::chrono::steady_clock;
    auto deadline = Clock::now() + rendererTimeout;
    std::int64_t received = 0;
    std::int64_t previousSize = -1;

    while (received < size) {
        // Reap before inspecting the file: when the child is finished, its
        // final write is already visible to fstat/pread.
        updateChild();
        struct stat st {};
        if (::fstat(m_fd, &st) != 0) {
            close();
            return received ? received : -1;
        }
        const auto written = std::int64_t(st.st_size);
        if (written > previousSize) {
            previousSize = written;
            deadline = Clock::now() + rendererTimeout;
        }

        const auto available = written > m_position
            ? ((written - m_position) / bytesPerFrame) * bytesPerFrame : 0;
        if (available > 0) {
            const auto requested = std::min({size - received, available, std::int64_t(1 << 20)});
            ssize_t count;
            do {
                count = ::pread(m_fd, destination + received, std::size_t(requested), off_t(m_position));
            } while (count < 0 && errno == EINTR);
            if (count <= 0 || count % bytesPerFrame) {
                close();
                return received ? received : -1;
            }
            received += count;
            m_position += count;
            continue;
        }

        if (m_pid < 0) {
            if (written % bytesPerFrame) m_success = false;
            return received ? received : (m_success ? 0 : -1);
        }
        // A seek ahead of the renderer waits only for the requested bytes.
        // Progress keeps the watchdog alive even on slow systems.
        if (Clock::now() >= deadline) {
            std::fprintf(stderr, "PC88/PC98: renderer made no progress for 15 seconds\n");
            close();
            return received ? received : -1;
        }
        std::this_thread::sleep_for(pollingInterval);
    }
    return received;
}

void PcmProcess::close()
{
    stopChild();
    if (m_fd >= 0) {
        ::close(m_fd);
        m_fd = -1;
    }
    m_position = 0;
    m_success = false;
}
}
