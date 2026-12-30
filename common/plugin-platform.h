// SPDX-License-Identifier: GPL-2.0-only
#pragma once
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QProcess>
#include <QSettings>
#include <QStandardPaths>
#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace pc98 {
inline QString helperExecutable(const QString &name)
{
#ifdef Q_OS_WIN
    return QDir(QCoreApplication::applicationDirPath()).filePath(name + QStringLiteral(".exe"));
#else
    return QDir(QDir::homePath() + QStringLiteral("/.local/libexec")).filePath(name);
#endif
}

inline QString sharedRhythmDirectory()
{
    return QDir(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation))
        .filePath(QStringLiteral("qmmp-pc88-pc98/rom"));
}

inline QString legacyRhythmDirectory(const QString &format)
{
#ifdef Q_OS_WIN
    Q_UNUSED(format);
    return sharedRhythmDirectory();
#else
    return QDir::homePath() + QStringLiteral("/.local/share/qmmp-") + format.toLower() +
           QStringLiteral("/rom");
#endif
}

inline bool hasRhythmRom(const QString &dir)
{
    const QFileInfo file(QDir(dir).filePath(QStringLiteral("ym2608_adpcm_rom.bin")));
    return file.isFile() && file.size() == 8192;
}

inline QString rhythmDirectory(const QString &format)
{
    QSettings settings;
    const auto configured = settings.value(format + QStringLiteral("/rhythm_dir")).toString().trimmed();
    if (!configured.isEmpty()) return QDir::cleanPath(configured);
    const auto legacy = legacyRhythmDirectory(format);
    if (hasRhythmRom(legacy)) return legacy;
    if (format == QStringLiteral("PMD") &&
        QFileInfo::exists(QDir(legacy).filePath(QStringLiteral("2608_BD.WAV")))) return legacy;
    const auto shared = sharedRhythmDirectory();
    if (hasRhythmRom(shared)) return shared;
    for (const auto &other : {QStringLiteral("PMD"), QStringLiteral("FMP"), QStringLiteral("VGM")}) {
        if (other == format) continue;
        const auto candidate = settings.value(other + QStringLiteral("/rhythm_dir"),
                                              legacyRhythmDirectory(other)).toString().trimmed();
        if (!candidate.isEmpty() && hasRhythmRom(candidate)) return QDir::cleanPath(candidate);
    }
    return shared;
}

inline void configureHelperProcess(QProcess &process)
{
#ifdef Q_OS_WIN
    process.setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments *args) {
        args->flags |= CREATE_NO_WINDOW;
    });
#else
    Q_UNUSED(process);
#endif
}
}
