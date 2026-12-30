// SPDX-License-Identifier: GPL-2.0-only
#include "vgm-metadata.h"
#include <QBuffer>
#include <QCoreApplication>
#include <QFile>
#include <QTemporaryDir>

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QTemporaryDir directory;
    if (!directory.isValid()) return 1;
    const auto path = directory.filePath(QStringLiteral("07 test.vgz"));
    vgm::TrackMetadata track;
    track.album = QStringLiteral("Original album");
    track.title = QStringLiteral("Native title");
    track.artist = QStringLiteral("Native author");
    track.date = QStringLiteral("1996-12-26");
    track.memo = QStringLiteral("Original notes");
    vgm::mergeMetadata(path, track);
    if (track.tags.value(Qmmp::TRACK) != QStringLiteral("7") ||
        track.tags.value(Qmmp::ALBUM) != track.album ||
        track.tags.value(Qmmp::YEAR) != QStringLiteral("1996") ||
        track.tags.value(Qmmp::COMMENT) != track.memo) return 2;
    QFile json(directory.filePath(QStringLiteral("metadata.json")));
    if (!json.open(QIODevice::WriteOnly)) return 3;
    json.write(R"({"version":1,"album":"Override","tracks":{"07 test.vgz":{"track":12,"title":"Corrected","memo_en":"Translation"}}})");
    json.close();
    vgm::mergeMetadata(path, track);
    if (track.tags.value(Qmmp::TRACK) != QStringLiteral("12") ||
        track.tags.value(Qmmp::ALBUM) != QStringLiteral("Override") ||
        track.tags.value(Qmmp::TITLE) != QStringLiteral("Corrected") ||
        track.memoEn != QStringLiteral("Translation") ||
        track.tags.value(Qmmp::COMMENT) != track.memo) return 4;
    QByteArray header(0x100, '\0');
    header.replace(0,4,"Vgm ");
    header[8]=char(0x70); header[9]=1; header[0x34]=char(0xcc);
    header[0x49]=char(0xe0); header[0x4a]=char(0x79);
    QBuffer buffer(&header);
    buffer.open(QIODevice::ReadOnly);
    if (!vgm::isVgmHeader(&buffer) || buffer.pos()!=0) return 5;
    header[0x4a]=0;
    if (vgm::isVgmHeader(&buffer)) return 6;
    header[0x45]=char(0x09); header[0x46]=char(0x3d); // 4 MHz
    header[0x44]=0;
    header[0x49]=0;
    if (!vgm::isVgmHeader(&buffer) || buffer.pos()!=0) return 7;
    header[0x49]=char(0xe0); header[0x4a]=char(0x79);
    if (vgm::isVgmHeader(&buffer)) return 8;
    return 0;
}
