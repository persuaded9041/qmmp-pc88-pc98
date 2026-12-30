// SPDX-License-Identifier: GPL-2.0-only
#include "fmp-metadata.h"
#include "album-metadata.h"
#include "fmp-protocol.h"

#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QSettings>

namespace fmp {
namespace {
constexpr int probeStartTimeoutMs = 3000;
constexpr int probeTimeoutMs = 8000;
}

QString helperPath()
{
    const auto overridePath = qEnvironmentVariable("QMMP_FMP_HELPER");
    if (!overridePath.isEmpty())
        return overridePath;
    return QDir::homePath() + QStringLiteral("/.local/libexec/qmmp-fmp-helper");
}

int loopCount()
{
    return qBound(minLoops, QSettings().value(QStringLiteral("FMP/loops"), defaultLoops).toInt(),
                  maxLoops);
}

QString rhythmDirectory()
{
    const auto directory = QSettings().value(
        QStringLiteral("FMP/rhythm_dir"),
        QDir::homePath() + QStringLiteral("/.local/share/qmmp-fmp/rom")).toString();
    return QDir::cleanPath(directory);
}

bool debugEnabled()
{
    return qEnvironmentVariableIsSet("QMMP_FMP_DEBUG");
}

QStringList helperArguments(const QString &mode, const QString &path, int loops,
                            const QString &rom, qint64 position)
{
    return {mode, path, QString::number(loops), rom, QString::number(position)};
}

bool isFmpHeader(QIODevice *input)
{
    if (!input)
        return false;
    const QByteArray header = input->peek(maxFileSize);
    return validHeader(reinterpret_cast<const unsigned char *>(header.constData()),
                       static_cast<std::size_t>(header.size()));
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
        file.size() >= maxFileSize || !isFmpHeader(&file))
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
        qWarning() << "FMP: helper unavailable" << process.errorString();
        return false;
    }
    if (!process.waitForFinished(probeTimeoutMs)) {
        process.kill();
        process.waitForFinished(1000);
        qWarning() << "FMP: probe timed out";
        return false;
    }
    if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0) {
        qWarning() << "FMP: probe failed" << process.exitCode();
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
