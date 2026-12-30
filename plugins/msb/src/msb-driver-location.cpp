// SPDX-License-Identifier: GPL-2.0-only
#include "msb-driver-location.h"
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSettings>
#include <QStandardPaths>

namespace msb {
namespace {
constexpr auto driverHash = "4f5be4e5d96cfe6f16ec6b9c7c2e0540193a0f189c8d86d2d21a5e73671f921b";
}
QString defaultDriverDirectory()
{
    return QDir(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation))
        .filePath(QStringLiteral("qmmp-pc88-pc98/msb"));
}

QString driverDirectory()
{
    const auto configured = QSettings().value(QStringLiteral("MSB/driver_dir")).toString().trimmed();
    return configured.isEmpty() ? defaultDriverDirectory() : QDir::cleanPath(configured);
}

QString compatibleDriverInDirectory(const QString &directory)
{
    if (directory.trimmed().isEmpty()) return {};
    const auto entries = QDir(directory).entryInfoList(QDir::Files, QDir::Name);
    for (const auto &entry : entries) {
        if (entry.fileName().compare(QStringLiteral("MBMUS.COM"), Qt::CaseInsensitive) ||
            entry.size() != 7577) continue;
        QFile file(entry.absoluteFilePath());
        if (file.open(QIODevice::ReadOnly) &&
            QCryptographicHash::hash(file.readAll(), QCryptographicHash::Sha256).toHex() == driverHash)
            return entry.absoluteFilePath();
    }
    return {};
}

QStringList driverSearchDirectories(const QString &track, const QString &fallback)
{
    const auto album = QFileInfo(track).absoluteDir();
    QStringList directories{album.absolutePath(), album.filePath(QStringLiteral("driver"))};
    // Search immediate album subdirectories only, not a whole library tree.
    // The conventional driver/ directory has priority over other subfolders.
    for (const auto &entry : album.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks, QDir::Name))
        directories << entry.absoluteFilePath();

    if (!fallback.trimmed().isEmpty()) directories << QDir(fallback).absolutePath();
    directories.removeDuplicates();
    return directories;
}

QString findDriver(const QString &track)
{
    for (const auto &directory : driverSearchDirectories(track, driverDirectory())) {
        const auto candidate = compatibleDriverInDirectory(directory);
        if (!candidate.isEmpty()) return candidate;
    }
    return {};
}
}
