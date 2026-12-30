// SPDX-License-Identifier: GPL-2.0-only
#include "fmp-factory.h"
#include "fmp-metadata.h"
#include "fmp-protocol.h"
#include "pcm-process.h"

#include <QDebug>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QStandardPaths>
#include <QFormLayout>
#include <QLineEdit>
#include <QMessageBox>
#include <QSettings>
#include <QSpinBox>
#include <qmmp/metadatamodel.h>

namespace {
using namespace fmp;

class DecoderFmp final : public Decoder
{
public:
    explicit DecoderFmp(const QString &path) : m_path(path) {}

    bool initialize() override
    {
        m_loops = loopCount();
        m_rom = rhythmDirectory();
        if (!probe(m_path, m_loops, m_rom, m_info))
            return false;

        configure(sampleRate, channels, Qmmp::PCM_S16LE);
        addMetaData(m_info.tags);
        setProperty(Qmmp::FORMAT_NAME, QStringLiteral("FMP"));
        return start();
    }

    qint64 totalTime() const override { return m_info.duration; }
    int bitrate() const override { return sampleRate * bitsPerSample * channels / 1000; }

    void seek(qint64 position) override
    {
        const auto ms = qBound<qint64>(0, position, m_info.duration);
        m_failed = !m_pcm.seek((ms * sampleRate / 1000) * bytesPerFrame);
    }

    qint64 read(unsigned char *data, qint64 maxSize) override
    {
        if (m_failed)
            return -1;

        const qint64 target = (maxSize / bytesPerFrame) * bytesPerFrame;
        if (target <= 0)
            return 0;

        qint64 size = m_pcm.read(data, target);
        if (size < 0) {
            m_failed = true;
            return -1;
        }
        if (size % bytesPerFrame != 0) {
            qWarning() << "FMP: incomplete PCM frame";
            m_failed = true;
            size -= size % bytesPerFrame;
        }
        return size;
    }

private:
    bool start()
    {
        const auto cacheRoot = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
        const auto directory = QDir(cacheRoot).filePath(QStringLiteral("fmp"));
        const auto program = QFile::encodeName(helperPath()).toStdString();
        std::vector<std::string> args;
        for (const auto &argument : helperArguments(QStringLiteral("play"), m_path, m_loops, m_rom))
            args.push_back(argument.toUtf8().toStdString());

        if (!cacheRoot.isEmpty() && QDir().mkpath(directory) &&
            m_pcm.start(program, args, QFile::encodeName(directory).toStdString(), debugEnabled()))
            return true;
        return m_pcm.start(program, args, QFile::encodeName(QDir::tempPath()).toStdString(),
                           debugEnabled());
    }

    QString m_path;
    QString m_rom;
    int m_loops = defaultLoops;
    TrackMetadata m_info;
    bool m_failed = false;
    pc98::PcmProcess m_pcm;
};

class FmpMetadataModel final : public MetaDataModel
{
public:
    explicit FmpMetadataModel(const TrackMetadata &metadata)
        : MetaDataModel(true), m_data(metadata) {}

    QList<MetaDataItem> extraProperties() const override
    {
        QList<MetaDataItem> items;
        if (!m_data.arranger.isEmpty())
            items << MetaDataItem(QStringLiteral("Arranger"), m_data.arranger.toHtmlEscaped());

        if (!m_data.memoEn.isEmpty() && m_data.memoEn != m_data.memo) {
            // Qmmp's Summary dialog renders extra property values as HTML.
            const auto translation = m_data.memoEn.toHtmlEscaped()
                                         .replace(QLatin1Char('\n'), QStringLiteral("<br/>"));
            items << MetaDataItem(QStringLiteral("Comment (English translation)"), translation);
        }

        if (m_data.loop > 0)
            items << MetaDataItem(QStringLiteral("FMP loop"), m_data.loop, QStringLiteral("ms"));
        return items;
    }

    QString coverPath() const override { return m_data.cover; }

private:
    TrackMetadata m_data;
};
}

bool FmpFactory::canDecode(QIODevice *input) const
{
    return isFmpHeader(input);
}

DecoderProperties FmpFactory::properties() const
{
    DecoderProperties result;
    result.name = tr("FMP (PC-98)");
    result.shortName = QStringLiteral("fmp");
    result.filters = {QStringLiteral("*.opi"), QStringLiteral("*.ovi"), QStringLiteral("*.ozi"),
                      QStringLiteral("*.OPI"), QStringLiteral("*.OVI"), QStringLiteral("*.OZI"),
                      QStringLiteral("*.fmp"), QStringLiteral("*.FMP")};
    result.description = tr("FMP music files");
    result.noInput = true;
    result.hasAbout = true;
    result.hasSettings = true;
    return result;
}

Decoder *FmpFactory::create(const QString &path, QIODevice *)
{
    return new DecoderFmp(path);
}

pc98::TrackList FmpFactory::createPlayList(const QString &path, TrackInfo::Parts parts,
                                            QStringList *)
{
    TrackMetadata metadata;
    if (!probe(path, loopCount(), rhythmDirectory(), metadata))
        return {};

    TrackInfo info(path);
    info.setDuration(metadata.duration);
    if (parts & TrackInfo::MetaData)
        info.setValues(metadata.tags);
    if (parts & TrackInfo::Properties) {
        info.setValue(Qmmp::FORMAT_NAME, QStringLiteral("FMP"));
        info.setValue(Qmmp::SAMPLERATE, sampleRate);
        info.setValue(Qmmp::CHANNELS, channels);
        info.setValue(Qmmp::BITS_PER_SAMPLE, bitsPerSample);
        info.setValue(Qmmp::BITRATE, sampleRate * bitsPerSample * channels / 1000);
    }
    return pc98::singleTrack(info);
}

MetaDataModel *FmpFactory::createMetaDataModel(const QString &path, bool)
{
    TrackMetadata metadata;
    return probe(path, loopCount(), rhythmDirectory(), metadata)
               ? new FmpMetadataModel(metadata) : nullptr;
}

QDialog *FmpFactory::createSettings(QWidget *parent)
{
    auto *dialog = new QDialog(parent);
    dialog->setWindowTitle(tr("FMP settings"));
    auto *form = new QFormLayout(dialog);

    auto *count = new QSpinBox(dialog);
    count->setRange(minLoops, maxLoops);
    count->setValue(loopCount());
    auto *rom = new QLineEdit(rhythmDirectory(), dialog);
    form->addRow(tr("Loop count"), count);
    form->addRow(tr("OPNA rhythm ROM directory"), rom);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, dialog);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, dialog, [dialog, count, rom]() {
        QSettings settings;
        settings.setValue(QStringLiteral("FMP/loops"), count->value());
        settings.setValue(QStringLiteral("FMP/rhythm_dir"), rom->text().trimmed());
        dialog->accept();
    });
    connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::reject);
    return dialog;
}

void FmpFactory::showAbout(QWidget *parent)
{
    QMessageBox::about(parent, tr("FMP for Qmmp"),
        tr("FMP for Qmmp %1 — 98fmplayer, native and JSON metadata. GPL-2.0.\n\nDeveloped with the assistance of ChatGPT (OpenAI).")
            .arg(QStringLiteral(FMP_PLUGIN_VERSION)));
}

QString FmpFactory::translation() const
{
    return {};
}
