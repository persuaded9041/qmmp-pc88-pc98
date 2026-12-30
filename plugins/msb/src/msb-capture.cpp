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
#include <QProcess>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryFile>
#include <QIODevice>

namespace msb {
namespace {
constexpr auto driverHash = "4f5be4e5d96cfe6f16ec6b9c7c2e0540193a0f189c8d86d2d21a5e73671f921b";
QString supportDir()
{
    return QDir(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation))
        .filePath(QStringLiteral("qmmp-pc88-pc98/msb"));
}
quint16 decodeWord(quint16 w)
{
    quint16 x = (w << 8) | (w >> 8);
    x = ~(quint16(x << 1) | (x >> 15));
    quint8 lo = x & 255, hi = x >> 8;
    return quint8((lo >> 4) | (lo << 4)) | (quint16(quint8((hi >> 2) | (hi << 6))) << 8);
}
bool validVgm(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return false;
    return vgm::isVgmHeader(&f);
}
QString driverPath(const QString &path)
{
    const auto dir = QFileInfo(path).absoluteDir();
    const QStringList candidates = {dir.filePath("driver/MBMUS.COM"), dir.filePath("MBMUS.COM"),
        dir.filePath("driver/mbmus.com"), dir.filePath("mbmus.com"), QDir(supportDir()).filePath("MBMUS.COM")};
    for (const auto &candidate : candidates) {
        QFile f(candidate);
        if (f.size() != 7577 || !f.open(QIODevice::ReadOnly)) continue;
        if (QCryptographicHash::hash(f.readAll(), QCryptographicHash::Sha256).toHex() == driverHash)
            return candidate;
    }
    return {};
}
}

bool isHeader(QIODevice *input)
{
    if (!input) return false;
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
}

namespace {
struct CaptureRequest {
    QString driver, target;
};

bool prepareCapture(const QString &path, CaptureRequest &request)
{
    QFile source(path);
    if (!source.open(QIODevice::ReadOnly) || !isHeader(&source)) return false;
    request.driver = driverPath(path);
    if (request.driver.isEmpty()) {
        qWarning() << "MBMUS: matching MBMUS.COM not found beside track or in" << supportDir();
        return false;
    }
    const auto hash = QCryptographicHash::hash(QByteArray("msb-capture-v2:") + source.readAll(),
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
    QTemporaryFile tmp(QFileInfo(target).absoluteDir().filePath("capture-XXXXXX.vgm"));
    if (!tmp.open()) return {};
    const auto name = tmp.fileName();
    tmp.close();
    auto python = qEnvironmentVariable("QMMP_MSB_PYTHON");
    auto script = qEnvironmentVariable("QMMP_MSB_CAPTURE");
#ifdef Q_OS_WIN
    if (python.isEmpty()) python = QDir(supportDir()).filePath("venv/Scripts/python.exe");
    if (script.isEmpty()) script = QDir(QCoreApplication::applicationDirPath()).filePath("msb-capture.py");
#else
    if (python.isEmpty()) python = QDir(supportDir()).filePath("venv/bin/python");
    if (script.isEmpty()) script = pc98::helperExecutable("msb-capture.py");
#endif
    QProcess proc;
    pc98::configureHelperProcess(proc);
    proc.start(python, {script, request.driver, path, name});
    if (!proc.waitForStarted(3000) || !proc.waitForFinished(50000)) {
        proc.kill(); proc.waitForFinished(1000);
        qWarning() << "MBMUS: capture unavailable or timed out";
        return {};
    }
    if (proc.exitStatus() != QProcess::NormalExit || proc.exitCode() != 0 || !validVgm(name)) {
        qWarning() << "MBMUS: capture failed" << proc.readAllStandardError();
        return {};
    }
    QFile::remove(target);
    if (!tmp.rename(target)) return {};
    tmp.setAutoRemove(false);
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
           QString *renderPath, QString *pendingCacheKey)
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
    info.format = QStringLiteral("MBMUSic (YM2608)");
    info.system = QStringLiteral("NEC PC-98");
    info.title = QFileInfo(path).completeBaseName();
    info.tags.clear();
    info.tags[Qmmp::TITLE] = info.title;
    pc98::mergeAlbumMetadata(path, info.tags, info.arranger, info.memo, info.memoEn, info.cover, true);
    if (renderPath) *renderPath = converted;
    return true;
}
}
