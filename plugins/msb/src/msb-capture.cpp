// SPDX-License-Identifier: GPL-2.0-only
#include "msb-capture.h"
#include "album-metadata.h"
#include "plugin-platform.h"
#include "vgm-format.h"
#include <QCryptographicHash>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLockFile>
#include <QSettings>
#include <QStandardPaths>
#include <QIODevice>
#include "mbmus/header.hpp"
#include "mbmus/vgm.hpp"
#include <QSaveFile>
#include <limits>
#include <stdexcept>

namespace msb {
namespace {
struct NativeOptions {
    mbmus::DriverRevision revision;
    mbmus::OpnChip chip;
    QByteArray revisionName;
    QByteArray cacheTag;
    std::optional<std::uint32_t> stopAfterIrqs;
};

NativeOptions options(const QString &path)
{
    using Revision = mbmus::DriverRevision;
    QSettings settings;
    constexpr std::pair<const char *, Revision> revisions[] = {
        {"1.02a", Revision::v1_02a}, {"1.03", Revision::v1_03},
        {"1.06", Revision::v1_06}, {"1.01b", Revision::v1_01b},
        {"0.86a", Revision::v0_86a}, {"0.86", Revision::v0_86}
    };
    NativeOptions result{Revision::v1_02a, mbmus::OpnChip::opna, "1.02a", {}, std::nullopt};
    QByteArray chipName{"opna"};
    const auto applyProfile = [&](const QByteArray &revision, const QByteArray &chip) {
        for (const auto &[name, value] : revisions) {
            if (revision == name) {
                result.revisionName = name;
                result.revision = value;
                break;
            }
        }
        if (chip == "opn" || chip == "opna") {
            chipName = chip;
            result.chip = chip == "opn" ? mbmus::OpnChip::opn : mbmus::OpnChip::opna;
        }
    };
    applyProfile(settings.value("MSB/revision").toByteArray(),
                 settings.value("MSB/chip").toByteArray());
    const auto album = pc98::readAlbumMetadata(path);
    const auto track = album.value("tracks").toObject()
                           .value(QFileInfo(path).fileName()).toObject();
    for (const auto &entry : {album, track}) {
        const auto profile = entry.value("mbmus").toObject();
        applyProfile(profile.value("revision").toString().toLatin1(),
                     profile.value("chip").toString().toLatin1());
    }
    result.cacheTag = result.revisionName + ':' + chipName;
    const auto stop = track.value("mbmus").toObject().value("stop_after_irqs").toInteger(-1);
    if (stop >= 0 && stop <= std::numeric_limits<std::uint32_t>::max()) {
        result.stopAfterIrqs = std::uint32_t(stop);
        result.cacheTag += ":stop:" + QByteArray::number(stop);
    }
    return result;
}

std::span<const std::uint8_t> asBytes(const QByteArray &bytes)
{
    return {reinterpret_cast<const std::uint8_t *>(bytes.constData()), std::size_t(bytes.size())};
}
bool validVgm(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return false;
    return vgm::isVgmHeader(&f);
}
}

bool isHeader(QIODevice *input)
{
    if (!input) return false;
    const auto size = input->size();
    if (size < 40 || size >= 0x3000) return false;
    try {
        const auto bytes = input->peek(size);
        mbmus::inspect_header(asBytes(bytes));
        return true;
    } catch (const std::invalid_argument &) {
        return false;
    }
}

namespace {
struct CaptureRequest {
    QString target;
    NativeOptions native{};
    QByteArray song, pcm;
};

bool prepareCapture(const QString &path, CaptureRequest &request)
{
    QFile source(path);
    if (!source.open(QIODevice::ReadOnly) || !isHeader(&source)) return false;
    request.native = options(path);
    request.song = source.read(0x3000);
    if (request.native.chip == mbmus::OpnChip::opna && request.native.revision == mbmus::DriverRevision::v0_86) {
        QFile bank(QFileInfo(path).dir().filePath(QStringLiteral("PCM.DAT")));
        if (bank.exists()) {
            if (!bank.open(QIODevice::ReadOnly) || bank.size() <= 64 || bank.size() > 64 + 4 * 0xffff)
                return false;
            request.pcm = bank.readAll();
            if (request.pcm.size() != bank.size()) return false;
        }
    }
    const auto hash = QCryptographicHash::hash(
        QByteArray("msb-native-v1:") + request.native.cacheTag + ':' +
        QCryptographicHash::hash(request.song, QCryptographicHash::Sha256) +
        QCryptographicHash::hash(request.pcm, QCryptographicHash::Sha256),
        QCryptographicHash::Sha256).toHex();
    const auto cache = QDir(QStandardPaths::writableLocation(QStandardPaths::CacheLocation))
        .filePath("msb");
    if (!QDir().mkpath(cache)) return false;
    request.target = QDir(cache).filePath(QString::fromLatin1(hash) + ".vgm");
    return true;
}

QString capturePrepared(const QString &path, const CaptureRequest &request)
{
    const auto &target = request.target;
    if (validVgm(target)) return target;
    QLockFile lock(target + ".lock");
    lock.setStaleLockTime(60000);
    if (!lock.tryLock(55000)) return {};
    if (validVgm(target)) return target;
    const auto converted = mbmus::capture_vgm(asBytes(request.song), request.native.chip,
                                              request.native.revision, asBytes(request.pcm), {},
                                              request.native.stopAfterIrqs);
    if (converted.error != mbmus::VgmError::none) {
        qWarning() << "MBMUS: native capture error" << unsigned(converted.error)
                   << "sequence error" << unsigned(converted.sequence_error)
                   << "track" << converted.track << "offset" << converted.offset << path;
        return {};
    }
    QSaveFile output(target);
    if (!output.open(QIODevice::WriteOnly) ||
        output.write(reinterpret_cast<const char *>(converted.bytes.data()),
                     qint64(converted.bytes.size())) != qint64(converted.bytes.size()) ||
        !output.commit()) return {};
    return target;
}
}

QString capture(const QString &path)
{
    CaptureRequest request;
    return prepareCapture(path, request) ? capturePrepared(path, request) : QString();
}

int loopCount()
{
    return qBound(vgm::minLoops, QSettings().value("MSB/loops", vgm::defaultLoops).toInt(), vgm::maxLoops);
}
QString rhythmDirectory()
{
    return pc98::rhythmDirectory("MSB");
}
bool probe(const QString &path, int loops, const QString &rom, vgm::TrackMetadata &info,
           QString *renderPath, QString *pendingCacheKey, QString *driverRevision)
{
    CaptureRequest request;
    if (!prepareCapture(path, request)) return false;
    QString converted;
    if (pendingCacheKey && !validVgm(request.target)) {
        // The sequence must be executed to obtain its true duration. The
        // playlist can use the sidecar tags immediately and update on play.
        *pendingCacheKey = request.target;
        info = {};
        info.rate = (7987200 + 72) / 144;
    } else {
        if (pendingCacheKey) pendingCacheKey->clear();
        converted = capturePrepared(path, request);
        if (converted.isEmpty() || !vgm::probe(converted, loops, rom, info)) return false;
    }
    info.format = request.native.chip == mbmus::OpnChip::opn
        ? QStringLiteral("MBMUSic (YM2203)") : QStringLiteral("MBMUSic (YM2608)");
    info.system = QStringLiteral("NEC PC-98");
    info.title = QFileInfo(path).completeBaseName();
    info.tags.clear();
    info.tags[Qmmp::TITLE] = info.title;
    pc98::mergeAlbumMetadata(path, info.tags, info.arranger, info.memo, info.memoEn, info.cover, true);
    if (renderPath) *renderPath = converted;
    if (driverRevision) {
        *driverRevision = QString::fromLatin1(request.native.revisionName);
    }
    return true;
}
}
