// SPDX-License-Identifier: GPL-2.0-only
#pragma once
#include "vgm-metadata.h"
class QIODevice;
namespace msb {
bool isHeader(QIODevice *input);
QString capture(const QString &path);
bool probe(const QString &path, int loops, const QString &rom, vgm::TrackMetadata &info,
           QString *renderPath = nullptr, QString *pendingCacheKey = nullptr,
           QString *driverRevision = nullptr);
int loopCount();
QString rhythmDirectory();
}
