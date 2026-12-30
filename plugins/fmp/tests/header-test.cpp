// SPDX-License-Identifier: GPL-2.0-only
#include "fmp-protocol.h"
#include <array>
#include <cstdlib>

int main()
{
    std::array<unsigned char, 120> data {};
    data[0] = 100;
    data[100] = 'F'; data[101] = 'M'; data[102] = 'C'; data[103] = 0x69;
    if (!fmp::validHeader(data.data(), data.size())) return 1;
    data[103] = 0x49;
    if (!fmp::validHeader(data.data(), data.size())) return 2;
    data[103] = 0x29;
    if (!fmp::validHeader(data.data(), data.size())) return 3;
    data[103] = 0x70;
    if (fmp::validHeader(data.data(), data.size())) return 4;
    data[0] = 119;
    if (fmp::validHeader(data.data(), data.size())) return 5;
    data[0] = 0;
    if (fmp::validHeader(data.data(), data.size())) return 6;
    if (fmp::validHeader(data.data(), 3)) return 7;
    return 0;
}
