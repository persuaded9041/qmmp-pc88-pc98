// SPDX-License-Identifier: GPL-2.0-only
#include "native-metadata.h"
#include "pmd-protocol.h"

#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

namespace {
void require(bool condition, const char *message)
{
    if (!condition) {
        std::cerr << message << '\n';
        std::exit(1);
    }
}

void word(std::vector<unsigned char> &bytes, size_t index, unsigned value)
{
    bytes[index + 1] = static_cast<unsigned char>(value);
    bytes[index + 2] = static_cast<unsigned char>(value >> 8);
}

void text(std::vector<unsigned char> &bytes, size_t index, const std::string &value)
{
    for (size_t i = 0; i < value.size(); ++i)
        bytes[index + 1 + i] = static_cast<unsigned char>(value[i]);
    bytes[index + 1 + value.size()] = 0;
}
}

int main()
{
    using namespace pmd;
    require(validHeader(0, 0x1a, 0), "Valid header rejected");
    require(!validHeader(0x10, 0x1a, 0), "Invalid header accepted");
    require(readNativeMetadata({}).title.empty(), "Empty input accepted");

    // A synthetic metadata pointer table only; contains no musical data.
    std::vector<unsigned char> bytes(160, 0);
    bytes[1] = 0x1a;
    word(bytes, 0x18, 40);
    word(bytes, 36, 44);
    bytes[39] = 0x40;
    word(bytes, 44, 80);
    word(bytes, 46, 90);
    word(bytes, 48, 100);
    word(bytes, 50, 110);
    word(bytes, 52, 120);
    text(bytes, 90, "Title");
    text(bytes, 100, "Composer");
    text(bytes, 110, "Arranger");
    text(bytes, 120, "\x82\xa0"); // CP932 for あ.

    const auto metadata = readNativeMetadata(bytes);
    require(metadata.title == "Title", "Title mismatch");
    require(metadata.composer == "Composer", "Composer mismatch");
    require(metadata.arranger == "Arranger", "Arranger mismatch");
    require(metadata.memos.size() == 1 && metadata.memos[0] == "\xe3\x81\x82", "Memo decoding failed");

    word(bytes, 46, 0xffff);
    require(readNativeMetadata(bytes).title.empty(), "Out-of-range pointer accepted");
    return 0;
}
