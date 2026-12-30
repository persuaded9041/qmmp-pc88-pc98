// SPDX-License-Identifier: GPL-2.0-only
#pragma once

#include <QMap>
#include <QString>
#include <QStringList>
#include <qmmp/qmmp.h>

class QIODevice;

namespace fmp {
struct TrackMetadata
{
    qint64 duration = 0;
    qint64 loop = 0;
    QString title;
    QString artist;
    QString arranger;
    QString memo;
    QString memoEn;
    QString cover;
    QMap<Qmmp::MetaData, QString> tags;
};

QString helperPath();
int loopCount();
QString rhythmDirectory();
bool debugEnabled();
QStringList helperArguments(const QString &mode, const QString &path, int loops,
                            const QString &rom, qint64 position = 0);
bool isFmpHeader(QIODevice *input);
void mergeMetadata(const QString &path, TrackMetadata &track);
bool probe(const QString &path, int loops, const QString &rom, TrackMetadata &track);
}
