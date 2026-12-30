// SPDX-License-Identifier: GPL-2.0-only
#include "native-metadata.h"
#include "pmd-protocol.h"

#include <cerrno>
#include <cstring>
#include <iconv.h>

namespace pmd {
namespace {
constexpr unsigned maxMemoLines = 128;
constexpr unsigned firstMemoIndex = 4;
constexpr unsigned tonePointerOffset = 0x18;

std::string toUtf8(const char *text, size_t length)
{
    size_t remaining = length;
    iconv_t converter = iconv_open("UTF-8", "CP932");
    if (converter == (iconv_t)-1)
        return {};

    std::string output(length * 4 + 8, '\0');
    char *source = const_cast<char *>(text);
    char *destination = output.data();
    size_t available = output.size();

    while (remaining) {
        if (iconv(converter, &source, &remaining, &destination, &available) != (size_t)-1)
            break;
        if (errno != EILSEQ && errno != EINVAL)
            break;

        ++source;
        --remaining;
        if (available) {
            *destination++ = '?';
            --available;
        }
    }

    iconv_close(converter);
    output.resize(output.size() - available);

    // Keep each field on one line in the helper protocol.
    for (char &character : output)
        if (character == '\n' || character == '\r' || character == '\t')
            character = ' ';
    while (!output.empty() && output.back() == ' ')
        output.pop_back();

    return output;
}
}

NativeMetadata readNativeMetadata(const std::vector<unsigned char> &data)
{
    NativeMetadata metadata;
    if (data.size() < minFileSize || data.size() >= maxFileSize ||
        data[1] != 0x1a || data[2] != 0)
        return metadata;

    const size_t size = data.size() - 1;
    const auto *bytes = data.data() + 1;
    const auto word = [&](size_t offset) -> unsigned {
        if (offset >= size || size - offset < 2)
            return 0;
        return unsigned(bytes[offset]) | (unsigned(bytes[offset + 1]) << 8);
    };

    const unsigned tone = word(tonePointerOffset);
    if (tone < 4 || tone > size)
        return metadata;

    const size_t header = tone - 4;
    const unsigned version = bytes[header + 2];
    if (version != 0x40 && (version < 0x41 || bytes[header + 3] != 0xfe))
        return metadata;

    // Later PMD versions add sample-bank slots before the text fields.
    const unsigned shift = unsigned(version >= 0x42) + unsigned(version >= 0x48);
    const unsigned table = word(header);
    if (!table)
        return metadata;

    for (unsigned index = 0; index < firstMemoIndex + maxMemoLines + shift; ++index) {
        const unsigned pointer = word(table + 2 * index);
        if (!pointer || pointer >= size || bytes[pointer] == '/')
            break;

        const auto *start = bytes + pointer;
        const auto *end = static_cast<const unsigned char *>(
            std::memchr(start, 0, size - pointer));
        if (!end)
            break;
        if (index < shift)
            continue;

        const auto value = toUtf8(reinterpret_cast<const char *>(start), size_t(end - start));
        switch (index - shift) {
        case 0:
            break; // Sample-bank slot; not descriptive metadata.
        case 1:
            metadata.title = value;
            break;
        case 2:
            metadata.composer = value;
            break;
        case 3:
            metadata.arranger = value;
            break;
        default:
            if (!value.empty())
                metadata.memos.push_back(value);
            break;
        }
    }
    return metadata;
}
}
