// SPDX-License-Identifier: GPL-2.0-only
#pragma once

#include "qmmp-compat.h"
#include <QMutex>
#include <QSet>
#include <QThreadPool>

class MsbFactory final : public QObject, public DecoderFactory
{
    Q_OBJECT
    Q_PLUGIN_METADATA(IID "org.qmmp.qmmp.DecoderFactoryInterface.1.0")
    Q_INTERFACES(DecoderFactory)

public:
    MsbFactory();
    ~MsbFactory() override;
    bool canDecode(QIODevice *input) const override;
    DecoderProperties properties() const override;
    Decoder *create(const QString &path, QIODevice *input) override;
    pc98::TrackList createPlayList(const QString &path, TrackInfo::Parts parts,
                                     QStringList *ignored) override;
    MetaDataModel *createMetaDataModel(const QString &path, bool readOnly) override;
    QDialog *createSettings(QWidget *parent) override;
    void showAbout(QWidget *parent) override;
    QString translation() const override;

private:
    void scheduleCapture(const QString &path, const QString &key);
    QMutex m_captureMutex;
    QSet<QString> m_pendingCaptures;
    QThreadPool m_capturePool;
};
