// SPDX-License-Identifier: GPL-2.0-only
#include "album-metadata.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
namespace pc98 {
namespace {
constexpr qint64 maxMetadataBytes = 1024 * 1024;
QString jsonText(const QJsonObject &object, const char *key)
{
    const auto value = object.value(QString::fromLatin1(key));
    if (value.isString())
        return value.toString().trimmed();
    if (value.isDouble())
        return QString::number(value.toInt());
    return {};
}

QJsonObject albumMetadata(const QDir &directory)
{
    QFile file(directory.filePath(QStringLiteral("metadata.json")));
    if (!file.open(QIODevice::ReadOnly) || file.size() > maxMetadataBytes)
        return {};

    const auto bytes = file.read(maxMetadataBytes + 1);
    if (bytes.size() > maxMetadataBytes)
        return {};

    const auto document = QJsonDocument::fromJson(bytes);
    if (!document.isObject() ||
        document.object().value(QStringLiteral("version")).toInt() != 1)
        return {};

    return document.object();
}

QString findCover(const QDir &directory, const QJsonObject &album)
{
    QStringList candidates;
    const auto custom = jsonText(album, "cover");
    const QStringList extensions = {QStringLiteral("jpg"), QStringLiteral("jpeg"),
                                    QStringLiteral("png"), QStringLiteral("webp")};

    // Cover paths are relative filenames, not arbitrary paths.
    if (!custom.isEmpty() && QFileInfo(custom).fileName() == custom &&
        extensions.contains(QFileInfo(custom).suffix().toLower()))
        candidates << custom;

    candidates << QStringLiteral("cover.jpg") << QStringLiteral("cover.png")
               << QStringLiteral("folder.jpg") << QStringLiteral("folder.png");

    for (const auto &candidate : candidates) {
        const QFileInfo image(directory.filePath(candidate));
        if (image.isFile() && image.isReadable())
            return image.absoluteFilePath();
    }
    return {};
}
}

QJsonObject readAlbumMetadata(const QString &path)
{
    return albumMetadata(QFileInfo(path).absoluteDir());
}

void mergeAlbumMetadata(const QString &path, QMap<Qmmp::MetaData, QString> &tags,
                        QString &arranger, const QString &memo, QString &memoEn,
                        QString &cover, bool looseTrackNumber)
{
    const QFileInfo file(path);
    const QDir directory = file.absoluteDir();
    const auto album = albumMetadata(directory);
    const auto track = album.value(QStringLiteral("tracks")).toObject()
                           .value(file.fileName()).toObject();

    const auto setTag = [&](Qmmp::MetaData key, const QJsonObject &object, const char *name) {
        const auto value = jsonText(object, name);
        if (!value.isEmpty())
            tags[key] = value;
    };

    setTag(Qmmp::ALBUM, album, "album");
    setTag(Qmmp::ALBUMARTIST, album, "album_artist");
    setTag(Qmmp::YEAR, album, "year");
    setTag(Qmmp::GENRE, album, "genre");
    setTag(Qmmp::DISCNUMBER, album, "disc");
    setTag(Qmmp::TITLE, track, "title");
    setTag(Qmmp::ARTIST, track, "artist");
    setTag(Qmmp::COMPOSER, track, "composer");
    setTag(Qmmp::TRACK, track, "track");

    if (tags[Qmmp::TITLE].isEmpty())
        tags[Qmmp::TITLE] = file.completeBaseName();

    if (!tags.contains(Qmmp::TRACK)) {
        const QRegularExpression numberedFile(looseTrackNumber
            ? QStringLiteral("^(\\d{1,4})(?:\\s+-\\s+|\\s+)")
            : QStringLiteral("^(\\d{1,4}) - "));
        const auto match = numberedFile.match(file.completeBaseName());
        if (match.hasMatch())
            tags[Qmmp::TRACK] = QString::number(match.captured(1).toInt());
    }

    const auto overrideArranger = jsonText(track, "arranger");
    if (!overrideArranger.isEmpty())
        arranger = overrideArranger;
    memoEn = jsonText(track, "memo_en");

    // The standard Comment tag preserves the original native memo.
    if (!memo.isEmpty())
        tags[Qmmp::COMMENT] = memo;

    cover = findCover(directory, album);
}

}
