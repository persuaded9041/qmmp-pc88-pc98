// SPDX-License-Identifier: GPL-2.0-only
#pragma once

#include <string>
#include <vector>

namespace pmd {
struct NativeMetadata
{
    std::string title;
    std::string composer;
    std::string arranger;
    std::vector<std::string> memos;
};

// PMD pointer-table offsets are relative to the second byte of the file.
NativeMetadata readNativeMetadata(const std::vector<unsigned char> &data);
}
