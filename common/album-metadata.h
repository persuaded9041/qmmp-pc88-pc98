// SPDX-License-Identifier: GPL-2.0-only
#pragma once
#include <QJsonObject>
#include <QMap>
#include <QString>
#include <qmmp/qmmp.h>
namespace pc98 {
QJsonObject readAlbumMetadata(const QString &path);
void mergeAlbumMetadata(const QString &path, QMap<Qmmp::MetaData, QString> &tags,
                        QString &arranger, const QString &memo, QString &memoEn,
                        QString &cover, bool looseTrackNumber = false);
}
