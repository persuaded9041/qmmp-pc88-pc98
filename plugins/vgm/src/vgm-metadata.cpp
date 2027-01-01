// SPDX-License-Identifier: GPL-2.0-only
#include "vgm-metadata.h"
#include "album-metadata.h"
#include "plugin-platform.h"
#include "vgm-format.h"

#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QSettings>
#include <zlib.h>

namespace vgm {
namespace {
constexpr int probeStartTimeoutMs = 3000;
constexpr int probeTimeoutMs = 8000;
}

QString helperPath()
{
    const auto overridePath = qEnvironmentVariable("QMMP_VGM_HELPER");
    if (!overridePath.isEmpty())
        return overridePath;
    return pc98::helperExecutable(QStringLiteral("qmmp-vgm-helper"));
}

int loopCount()
{
    return qBound(minLoops, QSettings().value(QStringLiteral("VGM/loops"), defaultLoops).toInt(),
                  maxLoops);
}

QString rhythmDirectory()
{
    return pc98::rhythmDirectory(QStringLiteral("VGM"));
}

bool debugEnabled()
{
    return qEnvironmentVariableIsSet("QMMP_VGM_DEBUG");
}

QStringList helperArguments(const QString &mode, const QString &path, int loops,
                            const QString &rom, qint64 position)
{
    return {mode, path, QString::number(loops), rom, QString::number(position)};
}

static Chip detectChip(QIODevice *input)
{
    if (!input) return Chip::None;
    const auto bytes = input->peek(4096);
    const auto *raw = reinterpret_cast<const unsigned char *>(bytes.constData());
    const auto chip = chipFromHeader(raw, size_t(bytes.size()));
    if (chip != Chip::None) return chip;
    if (bytes.size() < 2 || raw[0] != 0x1f || raw[1] != 0x8b) return Chip::None;
    unsigned char header[0x4c]{};
    z_stream stream{};
    stream.next_in = const_cast<unsigned char *>(raw);
    stream.avail_in = static_cast<uInt>(bytes.size());
    stream.next_out = header;
    stream.avail_out = sizeof(header);
    if (inflateInit2(&stream, 15+16) != Z_OK) return Chip::None;
    inflate(&stream, Z_NO_FLUSH);
    const auto result = chipFromHeader(header, size_t(stream.total_out));
    inflateEnd(&stream);
    return result;
}

bool isVgmHeader(QIODevice *input)
{
    return detectChip(input) != Chip::None;
}

void mergeMetadata(const QString &path, TrackMetadata &info)
{
    info.tags = {{Qmmp::TITLE, info.title},
                 {Qmmp::ARTIST, info.artist},
                 {Qmmp::COMPOSER, info.artist}, {Qmmp::ALBUM, info.album}};
    if (!info.date.isEmpty()) info.tags[Qmmp::YEAR] = info.date.left(4);

    pc98::mergeAlbumMetadata(path, info.tags, info.arranger, info.memo, info.memoEn, info.cover, true);
}

bool probe(const QString &path, int loops, const QString &rom, TrackMetadata &info)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() < 2 ||
        file.size() > qint64(maxFileSize))
        return false;
    const auto chip = detectChip(&file);
    if (chip == Chip::None) return false;
    file.close();

    QProcess process;
    pc98::configureHelperProcess(process);
    if (debugEnabled())
        process.setProcessChannelMode(QProcess::ForwardedErrorChannel);
    else
        process.setStandardErrorFile(QProcess::nullDevice());

    process.start(helperPath(), helperArguments(QStringLiteral("info"), path, loops, rom),
                  QIODevice::ReadOnly);
    if (!process.waitForStarted(probeStartTimeoutMs)) {
        qWarning() << "VGM: helper unavailable" << process.errorString();
        return false;
    }
    if (!process.waitForFinished(probeTimeoutMs)) {
        process.kill();
        process.waitForFinished(1000);
        qWarning() << "VGM: probe timed out";
        return false;
    }
    if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0) {
        qWarning() << "VGM: probe failed" << process.exitCode();
        return false;
    }

    const auto output = process.readAllStandardOutput();
    const auto first = output.indexOf('\n');
    const auto second = output.indexOf('\n', first+1);
    const auto third = output.indexOf('\n', second+1);
    if (first < 0 || second < 0 || third < 0) return false;
    bool ok = false;
    TrackMetadata result;
    result.chip = chip == Chip::OPN ? QStringLiteral("YM2203 (OPN)") : QStringLiteral("YM2608 (OPNA)");
    result.format = chip == Chip::OPN ? QStringLiteral("VGM (YM2203)") : QStringLiteral("VGM (YM2608)");
    result.duration = output.left(first).toLongLong(&ok);
    if (!ok || result.duration <= 0 || result.duration > maxDurationMs) return false;
    result.loop = output.mid(first+1, second-first-1).toLongLong();
    result.rate = output.mid(second+1, third-second-1).toInt(&ok);
    if (!ok || result.rate < 27000 || result.rate > 70000) return false;
    const auto fields = output.mid(third+1).split('\0');
    if (fields.size() != 12 || !fields.last().isEmpty()) return false;
    const auto text = [&](int index) { return QString::fromUtf8(fields[index]).trimmed(); };
    result.titleJa = text(1);
    result.title = text(0).isEmpty() ? result.titleJa : text(0);
    result.albumJa = text(3);
    result.album = text(2).isEmpty() ? result.albumJa : text(2);
    result.system = text(4).isEmpty() ? text(5) : text(4);
    result.artistJa = text(7);
    result.artist = text(6).isEmpty() ? result.artistJa : text(6);
    result.date = text(8);
    result.creator = text(9);
    result.memo = text(10);
    const auto revisionPrefix = QStringLiteral("MBMUSic driver revision: ");
    const auto firstNote = result.memo.section(QLatin1Char('\n'), 0, 0).trimmed();
    if (firstNote.startsWith(revisionPrefix)) {
        const auto revision = firstNote.mid(revisionPrefix.size());
        const QStringList supported{QStringLiteral("0.86"), QStringLiteral("0.86a"),
                                    QStringLiteral("1.01b"), QStringLiteral("1.02a"),
                                    QStringLiteral("1.03"), QStringLiteral("1.06")};
        if (supported.contains(revision)) result.mbmusRevision = revision;
    }
    mergeMetadata(path, result);
    info = result;
    return true;
}
}
