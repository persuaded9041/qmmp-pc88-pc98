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
#include <QDir>
#include <QDirIterator>
#include <QScopeGuard>
#include <QStandardPaths>
#include <QFile>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QPluginLoader>
#include <QSettings>
#include <QTemporaryDir>
#include <array>
#include <algorithm>
#include <memory>
#include <type_traits>
#include "mbmus/header.hpp"
#include <qmmp/metadatamodel.h>

namespace {
bool writeDiagnostic(const QString &path)
{
    // One sustained original FM diagnostic tone and an explicit stop.
    QByteArray data(38, '\0');
    QByteArray primary = QByteArray::fromHex("e60101010101000000001f1f1f1f00000000000000000f0f0f0f07eb01e264f430012269fd");
    for (unsigned track = 0; track < 17; ++track) {
        data[2 * track] = char(data.size());
        if (track == 0) data.append(primary);
        else data.append(char(0xfc));
    }
    if (data.size() % 2) data.append(char(0));
    std::array<std::uint16_t, 65536> inverse{};
    for (unsigned word = 0; word < inverse.size(); ++word)
        inverse[mbmus::decode_word(std::uint16_t(word))] = std::uint16_t(word);
    for (qsizetype i = 0; i < data.size(); i += 2) {
        const auto word = inverse[quint8(data[i]) | (quint16(quint8(data[i + 1])) << 8)];
        data[i] = char(word);
        data[i + 1] = char(word >> 8);
    }
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(data) == data.size();
}
} // namespace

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
    auto path = argc > 3 ? QString::fromLocal8Bit(argv[3]) : QString();
    qputenv("QMMP_VGM_HELPER", QFile::encodeName(QString::fromLocal8Bit(argv[2])));
    qputenv("XDG_CACHE_HOME", QFile::encodeName(directory.path()));
    QCoreApplication::setOrganizationName("QmmpMsbTest");
    const auto testName = QDir(directory.path()).dirName();
    QCoreApplication::setApplicationName(testName);
    // Qt uses the platform cache location on Windows even when XDG_CACHE_HOME is set.
    const auto cachePath = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
    if (!QDir::fromNativeSeparators(cachePath).split(QLatin1Char('/')).contains(testName))
        return 2;
    const auto removeCache = qScopeGuard([&] { QDir(cachePath).removeRecursively(); });
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, directory.path());
    const bool synthetic = path.isEmpty();
    const auto revision = qEnvironmentVariable("QMMP_TEST_MSB_REVISION", QStringLiteral("1.02a"));
    const auto chip = qEnvironmentVariable("QMMP_TEST_MSB_CHIP", QStringLiteral("opna"));
    {
        QSettings settings;
        settings.setValue("MSB/revision", synthetic ? QStringLiteral("0.86a") : revision);
        settings.setValue("MSB/chip", chip);
        if (qEnvironmentVariableIsSet("QMMP_TEST_MSB_LOOPS"))
            settings.setValue("MSB/loops", qEnvironmentVariableIntValue("QMMP_TEST_MSB_LOOPS"));
    }
    if (synthetic) {
        path = directory.filePath(QStringLiteral("diagnostic.msb"));
        if (!writeDiagnostic(path)) return 22;
        QFile metadata(directory.filePath(QStringLiteral("metadata.json")));
        if (!metadata.open(QIODevice::WriteOnly) ||
            metadata.write(R"({"version":1,"mbmus":{"revision":"1.02a","chip":"opn"},"tracks":{"diagnostic.msb":{"mbmus":{"chip":"opna"}}}})") < 0)
            return 25;
    }
    QPluginLoader loader(QString::fromLocal8Bit(argv[1]));
    auto *factory = qobject_cast<DecoderFactory *>(loader.instance());
    if (!factory) { qCritical() << loader.errorString(); return 4; }
    if (factory->properties().shortName != "msb" ||
        !factory->properties().filters.contains(QStringLiteral("*.msb"))) return 5;
    QBuffer invalid;
    invalid.setData(QByteArray(64, '\0'));
    invalid.open(QIODevice::ReadOnly);
    if (factory->canDecode(&invalid)) return 19;
#ifndef Q_OS_WIN
    // The dialog exposes the playback profile, loop count and rhythm ROM settings.
    {
        std::unique_ptr<QDialog> dialog(factory->createSettings(nullptr));
        if (!dialog || dialog->findChildren<QLineEdit *>().size() != 2 ||
            dialog->findChildren<QSpinBox *>().size() != 1 ||
            !dialog->findChildren<QCheckBox *>().isEmpty() ||
            dialog->findChildren<QComboBox *>().size() != 2) return 21;
    }
#endif
    // The distributed test requires no proprietary driver or music.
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
    qInfo() << "Uncached playlist entries:" << qMax(1, argc - 3) << "in" << timer.elapsed() << "ms";

    // Playback waits for a complete capture; subsequent imports use its duration.
    timer.restart();
    std::unique_ptr<Decoder> decoder(factory->create(path, nullptr));
    if (!decoder || !decoder->initialize()) return 9;
    qInfo() << "Decoder initialization:" << timer.elapsed() << "ms";
    if (synthetic) {
        QDirIterator captures(cachePath, {QStringLiteral("*.vgm")}, QDir::Files,
                              QDirIterator::Subdirectories);
        if (!captures.hasNext()) return 25;
        QFile vgm(captures.next());
        if (!vgm.open(QIODevice::ReadOnly) || !vgm.seek(0x48)) return 25;
        const auto clock = vgm.read(4);
        if (clock.size() != 4 || clock == QByteArray(4, '\0')) return 25;

        const std::unique_ptr<MetaDataModel> details(factory->createMetaDataModel(path, true));
        if (!details) return 26;
        const auto properties = details->extraProperties();
        if (std::none_of(properties.begin(), properties.end(), [](const MetaDataItem &item) {
            return item.name() == QStringLiteral("MBMUSic driver revision") &&
                   item.value().toString() == QStringLiteral("1.02a");
        })) return 26;
    }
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
    timer.restart();
    decoder->seek(position);
    if (decoder->read(second.data(), second.size()) != qint64(second.size()) || first != second) return 12;
    qInfo() << "Cached seek and read:" << timer.nsecsElapsed() / 1000 << "us";
    const auto hasSignal = [](const auto &buffer, qint64 size) {
        return std::any_of(buffer.begin(), buffer.begin() + size, [](unsigned char byte) {
            return byte != 0;
        });
    };
    bool audible = hasSignal(first, first.size());
    if (!audible) {
        decoder->seek(0);
        qint64 count;
        while ((count = decoder->read(first.data(), first.size())) > 0) {
            if (hasSignal(first, count)) {
                audible = true;
                break;
            }
        }
        if (count < 0) return 11;
    }
    // Read through the last 50 ms, including the end of a render with a fade.
    decoder->seek(duration - 50);
    qint64 tailBytes = 0;
    qint64 count;
    while ((count = decoder->read(second.data(), second.size())) > 0) {
        tailBytes += count;
        if (tailBytes > 16384) return 23;
    }
    if (count < 0 || tailBytes == 0) return 23;
    if (!audible) return 24;
    qInfo() << "PCM is non-zero; seek is repeatable.";
    decoder.reset();
    if (synthetic) {
        QFile metadata(directory.filePath(QStringLiteral("metadata.json")));
        const QByteArray stoppedProfile = R"({"version":1,"mbmus":{"revision":"1.02a","chip":"opna"},"tracks":{"diagnostic.msb":{"mbmus":{"stop_after_irqs":32}}}})";
        if (!metadata.open(QIODevice::WriteOnly) || metadata.write(stoppedProfile) != stoppedProfile.size())
            return 27;
        metadata.close();
        const std::unique_ptr<Decoder> stopped(factory->create(path, nullptr));
        if (!stopped || !stopped->initialize() || stopped->totalTime() <= 100 ||
            stopped->totalTime() >= duration)
            return 27;
    }
    for (int i = 4; i < argc; ++i) {
        const auto extra = QString::fromLocal8Bit(argv[i]);
        std::unique_ptr<Decoder> next(factory->create(extra, nullptr));
        if (!next || !next->initialize() || next->totalTime() <= 100) return 18;
    }
    return 0;
}
