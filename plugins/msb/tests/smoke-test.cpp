// SPDX-License-Identifier: GPL-2.0-only
#include <qmmp/decoderfactory.h>
#include <QCoreApplication>
#ifndef Q_OS_WIN
#include <QApplication>
#include <QDialog>
#include <QLineEdit>
#include <QSpinBox>
#include <QCheckBox>
#include <QComboBox>
#endif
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
#ifdef Q_OS_WIN
    QCoreApplication app(argc, argv);
#else
    QApplication app(argc, argv);
#endif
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
#ifndef Q_OS_WIN
    // The settings dialog exposes only loop count and the two resource directories.
    {
        std::unique_ptr<QDialog> dialog(factory->createSettings(nullptr));
        if (!dialog || dialog->findChildren<QLineEdit *>().size() != 3 ||
            dialog->findChildren<QSpinBox *>().size() != 1 ||
            !dialog->findChildren<QCheckBox *>().isEmpty() ||
            !dialog->findChildren<QComboBox *>().isEmpty()) return 21;
    }
#endif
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

    // Playback waits for a complete capture; subsequent imports use its duration.
    std::unique_ptr<Decoder> decoder(factory->create(path, nullptr));
    if (!decoder || !decoder->initialize()) return 9;
    const auto duration = decoder->totalTime();
    if (duration <= 100) return 8;
    timer.restart();
    tracks = factory->createPlayList(path, TrackInfo::AllParts, nullptr);
    if (tracks.size() != 1 || track(tracks.first()).duration() != duration ||
        track(tracks.first()).value(Qmmp::TITLE) != coldTitle) {
        clearTracks(tracks);
        return 16;
    }
    qInfo() << "Title:" << coldTitle << "Duration:" << duration << "ms"
            << "Cached playlist entry:" << timer.elapsed() << "ms";
    clearTracks(tracks);
    const auto position = qMin<qint64>(5000, duration/4);
    std::array<unsigned char, 4096> first{}, second{};
    decoder->seek(position);
    if (decoder->read(first.data(), first.size()) != qint64(first.size())) return 10;
    if (std::all_of(first.begin(), first.end(), [](unsigned char x) {return x == 0;})) return 11;
    decoder->seek(position);
    if (decoder->read(second.data(), second.size()) != qint64(second.size()) || first != second) return 12;
    qInfo() << "PCM is non-zero; seek is repeatable.";
    decoder.reset();
    for (int i = 4; i < argc; ++i) {
        const auto extra = QString::fromLocal8Bit(argv[i]);
        std::unique_ptr<Decoder> next(factory->create(extra, nullptr));
        if (!next || !next->initialize() || next->totalTime() <= 100) return 18;
    }
    return 0;
}
