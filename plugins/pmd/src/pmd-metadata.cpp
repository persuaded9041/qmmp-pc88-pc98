// SPDX-License-Identifier: GPL-2.0-only
#include "pmd-metadata.h"
#include "album-metadata.h"
#include "pmd-protocol.h"

#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QSettings>

namespace pmd {
namespace {
constexpr int probeStartTimeoutMs = 3000;
constexpr int probeTimeoutMs = 8000;
}

QString helperPath()
{
    const auto overridePath = qEnvironmentVariable("QMMP_PMD_HELPER");
    if (!overridePath.isEmpty())
        return overridePath;
    return QDir::homePath() + QStringLiteral("/.local/libexec/qmmp-pmd-helper");
}

int loopCount()
{
    return qBound(minLoops, QSettings().value(QStringLiteral("PMD/loops"), defaultLoops).toInt(),
                  maxLoops);
}

QString rhythmDirectory()
{
    const auto directory = QSettings().value(
        QStringLiteral("PMD/rhythm_dir"),
        QDir::homePath() + QStringLiteral("/.local/share/qmmp-pmd/rom")).toString();
    return QDir::cleanPath(directory);
}

bool debugEnabled()
{
    return qEnvironmentVariableIsSet("QMMP_PMD_DEBUG");
}

QStringList helperArguments(const QString &mode, const QString &path, int loops,
                            const QString &rom, qint64 position)
{
    return {mode, path, QString::number(loops), rom, QString::number(position)};
}

bool isPmdHeader(QIODevice *input)
{
    if (!input)
        return false;
    const QByteArray header = input->peek(3);
    return header.size() == 3 &&
           validHeader(static_cast<unsigned char>(header[0]),
                       static_cast<unsigned char>(header[1]),
                       static_cast<unsigned char>(header[2]));
}

void mergeMetadata(const QString &path, TrackMetadata &info)
{
    info.tags = {{Qmmp::TITLE, info.title},
                 {Qmmp::ARTIST, info.artist},
                 {Qmmp::COMPOSER, info.artist}};

    pc98::mergeAlbumMetadata(path, info.tags, info.arranger, info.memo, info.memoEn, info.cover);
}

bool probe(const QString &path, int loops, const QString &rom, TrackMetadata &info)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() < minFileSize ||
        file.size() >= maxFileSize || !isPmdHeader(&file))
        return false;
    file.close();

    QProcess process;
    if (debugEnabled())
        process.setProcessChannelMode(QProcess::ForwardedErrorChannel);
    else
        process.setStandardErrorFile(QProcess::nullDevice());

    process.start(helperPath(), helperArguments(QStringLiteral("info"), path, loops, rom),
                  QIODevice::ReadOnly);
    if (!process.waitForStarted(probeStartTimeoutMs)) {
        qWarning() << "PMD: helper unavailable" << process.errorString();
        return false;
    }
    if (!process.waitForFinished(probeTimeoutMs)) {
        process.kill();
        process.waitForFinished(1000);
        qWarning() << "PMD: probe timed out";
        return false;
    }
    if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0) {
        qWarning() << "PMD: probe failed" << process.exitCode();
        return false;
    }

    const auto lines = QString::fromUtf8(process.readAllStandardOutput()).split(QLatin1Char('\n'));
    if (lines.size() < 5)
        return false;

    bool ok = false;
    TrackMetadata result;
    result.duration = lines[0].toLongLong(&ok);
    if (!ok || result.duration <= 0 || result.duration > maxDurationMs)
        return false;

    result.loop = lines[1].toLongLong();
    result.title = lines[2].trimmed();
    result.artist = lines[3].trimmed();
    result.arranger = lines[4].trimmed();
    result.memo = lines.mid(5).join(QLatin1Char('\n')).trimmed();
    mergeMetadata(path, result);
    info = result;
    return true;
}
}
