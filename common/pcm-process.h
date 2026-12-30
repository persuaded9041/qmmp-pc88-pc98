// SPDX-License-Identifier: GPL-2.0-only
#pragma once

#include <cstdint>
#include <string>
#include <vector>
#ifndef _WIN32
#include <sys/types.h>
#endif

namespace pc98 {
// The renderer writes stereo PCM to an anonymous temporary file at full
// speed. The decoder owns its read position and can seek without restarting
// synthesis. The file disappears automatically even if the player crashes.
class PcmProcess
{
public:
    PcmProcess() = default;
    ~PcmProcess();
    PcmProcess(const PcmProcess &) = delete;
    PcmProcess &operator=(const PcmProcess &) = delete;

    bool start(const std::string &program, const std::vector<std::string> &arguments,
               const std::string &directory, bool debug = false);
    bool seek(std::int64_t byteOffset);
    std::int64_t read(unsigned char *destination, std::int64_t size);
    void close();

private:
    void updateChild();
    void stopChild();

#ifdef _WIN32
    void *m_file = nullptr;
    void *m_process = nullptr;
#else
    int m_fd = -1;
    pid_t m_pid = -1;
#endif
    std::int64_t m_position = 0;
    bool m_success = false;
};
}
