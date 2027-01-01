// SPDX-License-Identifier: GPL-2.0-only
#include <qmmp/decoderfactory.h>
#include <qmmp/metadatamodel.h>
#include <QCoreApplication>
#include <QFile>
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
    // Standalone mode also accepts an existing user-owned track in argv[4].
    if (argc != 5 && argc != 6) return 1;
    const bool diagnostic = argc == 6;
    QTemporaryDir directory;
    if (!directory.isValid()) return 2;
    const auto kind = QString::fromLocal8Bit(argv[2]);
    QString path, helper = QString::fromLocal8Bit(argv[3]);
    if (diagnostic) {
        if (QProcess::execute(QString::fromLocal8Bit(argv[4]),
            {QString::fromLocal8Bit(argv[5]), kind, directory.path()}) != 0) return 3;
        const auto suffix = kind == "pmd" ? ".m2" : kind == "fmp" ? ".ovi" : ".vgm";
        path = directory.filePath(QStringLiteral("diagnostic") + QString::fromLatin1(suffix));
    } else {
        path = QString::fromLocal8Bit(argv[4]);
    }
    const auto env = kind == "pmd" ? "QMMP_PMD_HELPER" : kind == "fmp" ? "QMMP_FMP_HELPER" : "QMMP_VGM_HELPER";
    qputenv(env, QFile::encodeName(helper));
    qputenv("XDG_CACHE_HOME", QFile::encodeName(directory.path()));
    QCoreApplication::setOrganizationName(QStringLiteral("QmmpPC88PC98Test"));
    QCoreApplication::setApplicationName(kind);
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, directory.path());

    QPluginLoader loader(QString::fromLocal8Bit(argv[1]));
    auto *factory = qobject_cast<DecoderFactory *>(loader.instance());
    if (!factory) { qCritical() << loader.errorString(); return 4; }
    if (factory->properties().shortName != kind) return 5;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || !factory->canDecode(&file)) return 6;
    auto tracks = factory->createPlayList(path, TrackInfo::AllParts, nullptr);
    if (tracks.size() != 1) { clearTracks(tracks); return 7; }
    const auto duration = track(tracks.first()).duration();
    const auto title = track(tracks.first()).value(Qmmp::TITLE);
    clearTracks(tracks);
    if (duration <= 100 || (diagnostic && (duration != 2000 || title != "Diagnostic"))) return 8;
    std::unique_ptr<Decoder> decoder(factory->create(path, nullptr));
    if (!decoder || !decoder->initialize() || decoder->totalTime() != duration) return 9;
    const auto position = qMin<qint64>(500, duration/4);
    std::array<unsigned char, 4096> first{}, second{};
    decoder->seek(position);
    if (decoder->read(first.data(), first.size()) != qint64(first.size())) return 10;
    decoder->seek(position);
    if (decoder->read(second.data(), second.size()) != qint64(second.size()) || first != second) return 11;
    if (diagnostic && kind == "vgmopna") {
        const std::unique_ptr<MetaDataModel> details(factory->createMetaDataModel(path, true));
        if (!details) return 13;
        const auto properties = details->extraProperties();
        const auto hasProperty = [&](const QString &name, const QString &value) {
            return std::any_of(properties.begin(), properties.end(), [&](const MetaDataItem &item) {
                return item.name() == name && item.value().toString() == value;
            });
        };
        if (!hasProperty(QStringLiteral("Sound chip"), QStringLiteral("YM2203 (OPN)")) ||
            !hasProperty(QStringLiteral("MBMUSic source revision"), QStringLiteral("1.06"))) return 13;
        for (size_t i = 0; i < first.size(); i += 4)
            if (first[i] != first[i+2] || first[i+1] != first[i+3]) return 12;
    }
    return 0;
}
