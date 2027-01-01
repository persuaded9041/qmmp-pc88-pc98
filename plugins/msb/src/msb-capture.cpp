// SPDX-License-Identifier: GPL-2.0-only
#include "msb-capture.h"
#include "msb-driver-location.h"
#include "album-metadata.h"
#include "plugin-platform.h"
#include "vgm-format.h"
#include <QCryptographicHash>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLockFile>
#include <QProcess>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryFile>
#include <QIODevice>
#ifdef MSB_NATIVE_BACKEND
#include "mbmus/header.hpp"
#include "mbmus/vgm.hpp"
#include <QSaveFile>
#include <limits>
#include <stdexcept>
#endif

namespace msb {
namespace {
#ifdef MSB_NATIVE_BACKEND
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
#else
quint16 decodeWord(quint16 w)
{
    quint16 x = (w << 8) | (w >> 8);
    x = ~(quint16(x << 1) | (x >> 15));
    quint8 lo = x & 255, hi = x >> 8;
    return quint8((lo >> 4) | (lo << 4)) | (quint16(quint8((hi >> 2) | (hi << 6))) << 8);
}
#endif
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
#ifdef MSB_NATIVE_BACKEND
    const auto size = input->size();
    if (size < 40 || size >= 0x3000) return false;
    try {
        const auto bytes = input->peek(size);
        mbmus::inspect_header(asBytes(bytes));
        return true;
    } catch (const std::invalid_argument &) {
        return false;
    }
#else
    const auto bytes = input->peek(34);
    const auto size = input->size();
    if (bytes.size() != 34 || size < 40 || size >= 0x3000 || (size & 1)) return false;
    quint16 previous = 0;
    for (int i=0; i<17; ++i) {
        const auto w = quint16(quint8(bytes[2*i])) | (quint16(quint8(bytes[2*i+1])) << 8);
        const auto offset = decodeWord(w);
        if ((i==0 && offset!=38) || offset<=previous || offset>=size) return false;
        previous = offset;
    }
    return true;
#endif
}

namespace {
struct CaptureRequest {
    QString target;
#ifdef MSB_NATIVE_BACKEND
    NativeOptions native{};
    QByteArray song, pcm;
#else
    QString driver;
#endif
};

bool prepareCapture(const QString &path, CaptureRequest &request)
{
    QFile source(path);
    if (!source.open(QIODevice::ReadOnly) || !isHeader(&source)) return false;
#ifdef MSB_NATIVE_BACKEND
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
#else
    request.driver = findDriver(path);
    if (request.driver.isEmpty()) {
        qWarning() << "MBMUS: matching MBMUS.COM not found beside track or in" << driverDirectory();
        return false;
    }
    const auto hash = QCryptographicHash::hash(QByteArray("msb-capture-v2:") + source.readAll(),
                                                QCryptographicHash::Sha256).toHex();
#endif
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
#ifdef MSB_NATIVE_BACKEND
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
#else
    QTemporaryFile tmp(QFileInfo(target).absoluteDir().filePath("capture-XXXXXX.vgm"));
    if (!tmp.open()) return {};
    const auto name = tmp.fileName();
    tmp.close();
    auto helper = qEnvironmentVariable("QMMP_MSB_HELPER");
    if (helper.isEmpty()) helper = pc98::helperExecutable("qmmp-msb-helper");
    QProcess proc;
    pc98::configureHelperProcess(proc);
    proc.start(helper, {request.driver, path, name});
    if (!proc.waitForStarted(3000)) {
        qWarning() << "MBMUS: capture helper unavailable" << helper << proc.errorString();
        return {};
    }
    if (!proc.waitForFinished(50000)) {
        proc.kill(); proc.waitForFinished(1000);
        qWarning() << "MBMUS: capture timed out";
        return {};
    }
    if (proc.exitStatus() != QProcess::NormalExit || proc.exitCode() != 0 || !validVgm(name)) {
        qWarning() << "MBMUS: capture failed" << proc.readAllStandardError();
        return {};
    }
    QFile::remove(target);
    if (!tmp.rename(target)) return {};
    tmp.setAutoRemove(false);
#endif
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
#ifdef MSB_NATIVE_BACKEND
    info.format = request.native.chip == mbmus::OpnChip::opn
        ? QStringLiteral("MBMUSic (YM2203)") : QStringLiteral("MBMUSic (YM2608)");
#else
    info.format = QStringLiteral("MBMUSic (YM2608)");
#endif
    info.system = QStringLiteral("NEC PC-98");
    info.title = QFileInfo(path).completeBaseName();
    info.tags.clear();
    info.tags[Qmmp::TITLE] = info.title;
    pc98::mergeAlbumMetadata(path, info.tags, info.arranger, info.memo, info.memoEn, info.cover, true);
    if (renderPath) *renderPath = converted;
    if (driverRevision) {
#ifdef MSB_NATIVE_BACKEND
        *driverRevision = QString::fromLatin1(request.native.revisionName);
#else
        driverRevision->clear();
#endif
    }
    return true;
}
}
