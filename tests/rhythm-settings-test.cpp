// SPDX-License-Identifier: GPL-2.0-only
#include "plugin-platform.h"
#include <QCoreApplication>
#include <QFile>
#include <QSettings>
#include <QTemporaryDir>

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QTemporaryDir directory;
    if (!directory.isValid()) return 1;
    QCoreApplication::setOrganizationName(QStringLiteral("QmmpPC88PC98Test"));
    QCoreApplication::setApplicationName(QStringLiteral("RhythmSettingsTest"));
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, directory.path());
    QSettings settings;
    settings.clear();
    const auto romDir = directory.filePath(QStringLiteral("ROM folder"));
    if (!QDir().mkpath(romDir)) return 2;
    const auto path = QDir(romDir).filePath(QStringLiteral("ym2608_adpcm_rom.bin"));
    if (pc98::hasRhythmRom(romDir)) return 3;
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(QByteArray(8191, 0)) != 8191) return 4;
    file.close();
    if (pc98::hasRhythmRom(romDir)) return 5;
    if (!file.open(QIODevice::Append) || file.write("\0", 1) != 1) return 6;
    file.close();
    if (!pc98::hasRhythmRom(romDir)) return 7;
    // The test data only check file length; they are not an actual rhythm ROM.
    settings.setValue(QStringLiteral("PMD/rhythm_dir"), romDir);
    settings.sync();
    if (pc98::rhythmDirectory(QStringLiteral("PMD")) != romDir) return 8;
    const auto explicitDir = directory.filePath(QStringLiteral("explicit"));
    settings.setValue(QStringLiteral("FMP/rhythm_dir"), explicitDir);
    settings.sync();
    if (pc98::rhythmDirectory(QStringLiteral("FMP")) != explicitDir) return 9;
    return 0;
}
