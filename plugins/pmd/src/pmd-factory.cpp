// SPDX-License-Identifier: GPL-2.0-only
#include "pmd-factory.h"
#include "pmd-metadata.h"
#include "pmd-protocol.h"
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
using namespace pmd;

class DecoderPmd final : public Decoder
{
public:
    explicit DecoderPmd(const QString &path) : m_path(path) {}

    bool initialize() override
    {
        m_loops = loopCount();
        m_rom = rhythmDirectory();
        if (!probe(m_path, m_loops, m_rom, m_info))
            return false;

        configure(sampleRate, channels, Qmmp::PCM_S16LE);
        addMetaData(m_info.tags);
        setProperty(Qmmp::FORMAT_NAME, QStringLiteral("PMD"));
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
            qWarning() << "PMD: incomplete PCM frame";
            m_failed = true;
            size -= size % bytesPerFrame;
        }
        return size;
    }

private:
    bool start()
    {
        const auto cacheRoot = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
        const auto directory = QDir(cacheRoot).filePath(QStringLiteral("pmd"));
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

class PmdMetadataModel final : public MetaDataModel
{
public:
    explicit PmdMetadataModel(const TrackMetadata &metadata)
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
            items << MetaDataItem(QStringLiteral("PMD loop"), m_data.loop, QStringLiteral("ms"));
        return items;
    }

    QString coverPath() const override { return m_data.cover; }

private:
    TrackMetadata m_data;
};
}

bool PmdFactory::canDecode(QIODevice *input) const
{
    return isPmdHeader(input);
}

DecoderProperties PmdFactory::properties() const
{
    DecoderProperties result;
    result.name = tr("PMD (PC-88/PC-98)");
    result.shortName = QStringLiteral("pmd");
    result.filters = {QStringLiteral("*.m"), QStringLiteral("*.m2"),
                      QStringLiteral("*.M"), QStringLiteral("*.M2")};
    result.description = tr("PMD music files");
    result.noInput = true;
    result.hasAbout = true;
    result.hasSettings = true;
    return result;
}

Decoder *PmdFactory::create(const QString &path, QIODevice *)
{
    return new DecoderPmd(path);
}

pc98::TrackList PmdFactory::createPlayList(const QString &path, TrackInfo::Parts parts,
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
        info.setValue(Qmmp::FORMAT_NAME, QStringLiteral("PMD"));
        info.setValue(Qmmp::SAMPLERATE, sampleRate);
        info.setValue(Qmmp::CHANNELS, channels);
        info.setValue(Qmmp::BITS_PER_SAMPLE, bitsPerSample);
        info.setValue(Qmmp::BITRATE, sampleRate * bitsPerSample * channels / 1000);
    }
    return pc98::singleTrack(info);
}

MetaDataModel *PmdFactory::createMetaDataModel(const QString &path, bool)
{
    TrackMetadata metadata;
    return probe(path, loopCount(), rhythmDirectory(), metadata)
               ? new PmdMetadataModel(metadata) : nullptr;
}

QDialog *PmdFactory::createSettings(QWidget *parent)
{
    auto *dialog = new QDialog(parent);
    dialog->setWindowTitle(tr("PMD settings"));
    auto *form = new QFormLayout(dialog);

    auto *count = new QSpinBox(dialog);
    count->setRange(minLoops, maxLoops);
    count->setValue(loopCount());
    auto *rom = new QLineEdit(rhythmDirectory(), dialog);
    form->addRow(tr("Loop count"), count);
    form->addRow(tr("OPNA rhythm ROM / WAV directory"), rom);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, dialog);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, dialog, [dialog, count, rom]() {
        QSettings settings;
        settings.setValue(QStringLiteral("PMD/loops"), count->value());
        settings.setValue(QStringLiteral("PMD/rhythm_dir"), rom->text().trimmed());
        dialog->accept();
    });
    connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::reject);
    return dialog;
}

void PmdFactory::showAbout(QWidget *parent)
{
    QMessageBox::about(parent, tr("PMD for Qmmp"),
        tr("PMD for Qmmp %1 — PMDWin / ymfm, fast seeking, native and JSON metadata. GPL-2.0.\n\nDeveloped with the assistance of ChatGPT (OpenAI).")
            .arg(QStringLiteral(PMD_PLUGIN_VERSION)));
}

QString PmdFactory::translation() const
{
    return {};
}
