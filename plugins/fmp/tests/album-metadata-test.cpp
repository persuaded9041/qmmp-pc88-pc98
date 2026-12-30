// SPDX-License-Identifier: GPL-2.0-only
#include "fmp-metadata.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <cstdlib>
#include <iostream>

namespace {
void require(bool condition, const char *message)
{
    if (!condition) {
        std::cerr << message << '\n';
        std::exit(1);
    }
}
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QTemporaryDir directory;
    require(directory.isValid(), "Could not create temporary directory");
    const auto path = QDir(directory.path()).filePath(QStringLiteral("01 - Example.ozi"));

    fmp::TrackMetadata native;
    native.artist = QStringLiteral("Composer");
    native.memo = QStringLiteral("あ");
    fmp::mergeMetadata(path, native);

    require(native.tags.value(Qmmp::TITLE) == QStringLiteral("01 - Example"),
            "Filename fallback failed");
    require(native.tags.value(Qmmp::TRACK) == QStringLiteral("1"), "Track fallback failed");
    require(native.tags.value(Qmmp::COMMENT) == native.memo, "Native comment missing");

    QFile json(QDir(directory.path()).filePath(QStringLiteral("metadata.json")));
    require(json.open(QIODevice::WriteOnly), "Could not write sidecar");
    json.write(R"JSON({
      "version": 1,
      "album": "Example album",
      "album_artist": "Various Artists",
      "year": 1995,
      "genre": "Chiptune",
      "disc": 1,
      "tracks": {
        "01 - Example.ozi": {
          "title": "Example",
          "artist": "Artist",
          "composer": "Composer",
          "track": 1,
          "memo_en": "English translation"
        }
      }
    })JSON");
    json.close();

    fmp::mergeMetadata(path, native);
    require(native.tags.value(Qmmp::TITLE) == QStringLiteral("Example"), "Title override failed");
    require(native.tags.value(Qmmp::ARTIST) == QStringLiteral("Artist"), "Artist override failed");
    require(native.tags.value(Qmmp::COMPOSER) == QStringLiteral("Composer"), "Composer missing");
    require(native.tags.value(Qmmp::ALBUM) == QStringLiteral("Example album"), "Album missing");
    require(native.tags.value(Qmmp::YEAR) == QStringLiteral("1995"), "Year missing");
    require(native.tags.value(Qmmp::COMMENT) == native.memo, "Original comment overwritten");
    require(native.memoEn == QStringLiteral("English translation"), "Translation missing");

    require(json.open(QIODevice::WriteOnly | QIODevice::Truncate), "Could not write invalid JSON");
    json.write("{ malformed");
    json.close();
    fmp::mergeMetadata(path, native);
    require(native.tags.value(Qmmp::ALBUM).isEmpty(), "Invalid JSON retained stale metadata");
    require(native.memoEn.isEmpty(), "Invalid JSON retained stale translation");
    return 0;
}
