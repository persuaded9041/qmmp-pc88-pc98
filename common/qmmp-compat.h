// SPDX-License-Identifier: GPL-2.0-only
#pragma once
#include <qmmp/decoderfactory.h>
#include <utility>
namespace pc98 {
using TrackList = decltype(std::declval<DecoderFactory &>().createPlayList(
    QString(), TrackInfo::Parts(), nullptr));
inline TrackList singleTrack(const TrackInfo &info)
{
#if QMMP_VERSION_INT >= 0x020400
    return {info};
#else
    return {new TrackInfo(info)};
#endif
}
}
