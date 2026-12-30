// SPDX-License-Identifier: GPL-2.0-only
#include <qmmp/decoderfactory.h>
#include <QCoreApplication>
#include <QBuffer>
#include <QFile>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QPluginLoader>
#include <QProcess>
#include <QSettings>
#include <QTemporaryDir>
#include <array>
#include <algorithm>
#include <memory>
#include <type_traits>
template<class T> const TrackInfo &track(const T &item)
{
    if constexpr (std::is_pointer_v<T>) return *item;
    else return item;
}
template<class T> void clearTracks(QList<T> &items)
{
    if constexpr (std::is_pointer_v<T>) qDeleteAll(items);
    items.clear();
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    if (argc < 3) {
        qCritical("Usage: msb-smoke-test libmsb.so qmmp-vgm-helper [track.msb [other tracks...]]");
        return 1;
    }
    QTemporaryDir directory;
    if (!directory.isValid()) return 2;
    const auto path = argc > 3 ? QString::fromLocal8Bit(argv[3]) : QString();
    qputenv("QMMP_VGM_HELPER", QFile::encodeName(QString::fromLocal8Bit(argv[2])));
    qputenv("XDG_CACHE_HOME", QFile::encodeName(directory.path()));
    QCoreApplication::setOrganizationName("QmmpMsbTest");
    QCoreApplication::setApplicationName("msb");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, directory.path());
    QPluginLoader loader(QString::fromLocal8Bit(argv[1]));
    auto *factory = qobject_cast<DecoderFactory *>(loader.instance());
    if (!factory) { qCritical() << loader.errorString(); return 4; }
    if (factory->properties().shortName != "msb" ||
        !factory->properties().filters.contains(QStringLiteral("*.msb"))) return 5;
    QBuffer invalid;
    invalid.setData(QByteArray(64, '\0'));
    invalid.open(QIODevice::ReadOnly);
    if (factory->canDecode(&invalid)) return 19;
    // Verify that the native capture process can actually execute using the
    // packaged runtime, rather than only testing that the plugin loads.
    const auto captureHelper = qEnvironmentVariable("QMMP_MSB_HELPER");
    if (!captureHelper.isEmpty()) {
        QProcess capture;
        capture.start(captureHelper, {QStringLiteral("--self-test")});
        if (!capture.waitForStarted(5000) || !capture.waitForFinished(10000) ||
            capture.exitStatus() != QProcess::NormalExit || capture.exitCode() != 0 ||
            !capture.readAllStandardOutput().contains("MSB capture protocol passed")) {
            qCritical() << capture.errorString() << capture.readAllStandardError();
            return 20;
        }
    }
    // The distributed test requires no proprietary driver or music.
    if (path.isEmpty()) return 0;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || !factory->canDecode(&file)) return 6;
    QElapsedTimer timer;
    timer.start();
    auto tracks = factory->createPlayList(path, TrackInfo::AllParts, nullptr);
    if (tracks.size() != 1) { clearTracks(tracks); return 7; }
    if (track(tracks.first()).duration() != 0 || track(tracks.first()).value(Qmmp::TITLE).isEmpty()) {
        clearTracks(tracks);
        return 15;
    }
    const auto coldTitle = track(tracks.first()).value(Qmmp::TITLE);
    clearTracks(tracks);
    for (int i = 4; i < argc; ++i) {
        tracks = factory->createPlayList(QString::fromLocal8Bit(argv[i]), TrackInfo::AllParts, nullptr);
        if (tracks.size() != 1 || track(tracks.first()).value(Qmmp::TITLE).isEmpty()) {
            clearTracks(tracks);
            return 17;
        }
        clearTracks(tracks);
    }
    qInfo() << "Uncached playlist entries:" << argc - 3 << "in" << timer.elapsed() << "ms";

    // Full-duration mode must wait for the background capture (if active).
    QSettings settings;
    settings.setValue(QStringLiteral("MSB/fast_playlist"), false);
    settings.sync();
    tracks = factory->createPlayList(path, TrackInfo::AllParts, nullptr);
    if (tracks.size() != 1) { clearTracks(tracks); return 7; }
    const auto duration = track(tracks.first()).duration();
    const auto title = track(tracks.first()).value(Qmmp::TITLE);
    qInfo() << "Title:" << title << "Duration:" << duration << "ms"
            << "Album:" << track(tracks.first()).value(Qmmp::ALBUM)
            << "Track:" << track(tracks.first()).value(Qmmp::TRACK);
    clearTracks(tracks);
    if (duration <= 100 || coldTitle != title) return 8;

    // Fast loading also reports the known duration for cached tracks.
    settings.remove(QStringLiteral("MSB/fast_playlist"));
    settings.sync();
    timer.restart();
    tracks = factory->createPlayList(path, TrackInfo::AllParts, nullptr);
    if (tracks.size() != 1 || track(tracks.first()).duration() != duration) {
        clearTracks(tracks);
        return 16;
    }
    qInfo() << "Cached playlist entry:" << timer.elapsed() << "ms";
    clearTracks(tracks);
    const auto position = qMin<qint64>(5000, duration/4);
    std::array<unsigned char, 4096> baseline{}, ymfmPcm{};
    for (const auto &engine : {QStringLiteral("libopna"), QStringLiteral("ymfm"), QString()}) {
        QSettings settings;
        if (engine.isEmpty()) settings.remove(QStringLiteral("MSB/engine"));
        else settings.setValue(QStringLiteral("MSB/engine"), engine);
        settings.sync();
        std::unique_ptr<Decoder> decoder(factory->create(path, nullptr));
        if (!decoder || !decoder->initialize() || decoder->totalTime() != duration) return 9;
        std::array<unsigned char, 4096> first{}, second{};
        decoder->seek(position);
        if (decoder->read(first.data(), first.size()) != qint64(first.size())) return 10;
        if (std::all_of(first.begin(), first.end(), [](unsigned char x) {return x == 0;})) return 11;
        decoder->seek(position);
        if (decoder->read(second.data(), second.size()) != qint64(second.size()) || first != second) return 12;
        if (engine == QStringLiteral("libopna")) baseline = first;
        else if (engine == QStringLiteral("ymfm")) {
            if (baseline == first) return 13;
            ymfmPcm = first;
        } else if (ymfmPcm != first) return 14;
        qInfo() << (engine.isEmpty() ? QStringLiteral("default (ymfm)") : engine)
                << "PCM is non-zero; seek is repeatable.";
    }
    // Finish any additional album captures and verify that each is playable
    // and has a positive duration, without removing the temporary cache early.
    settings.setValue(QStringLiteral("MSB/fast_playlist"), false);
    settings.sync();
    for (int i = 4; i < argc; ++i) {
        tracks = factory->createPlayList(QString::fromLocal8Bit(argv[i]), TrackInfo::AllParts, nullptr);
        if (tracks.size() != 1 || track(tracks.first()).duration() <= 100) {
            clearTracks(tracks);
            return 18;
        }
        clearTracks(tracks);
    }
    return 0;
}
