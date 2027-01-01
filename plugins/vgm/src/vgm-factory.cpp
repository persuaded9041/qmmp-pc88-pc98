// SPDX-License-Identifier: GPL-2.0-only
#include "vgm-factory.h"
#include "rhythm-settings.h"
#include "vgm-metadata.h"
#include "vgm-format.h"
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
using namespace vgm;

class DecoderVgm final : public Decoder
{
public:
    explicit DecoderVgm(const QString &path) : m_path(path) {}

    bool initialize() override
    {
        m_loops = loopCount();
        m_rom = rhythmDirectory();
        if (!probe(m_path, m_loops, m_rom, m_info))
            return false;

        configure(m_info.rate, channels, Qmmp::PCM_S16LE);
        addMetaData(m_info.tags);
        setProperty(Qmmp::FORMAT_NAME, m_info.format);
        return start();
    }

    qint64 totalTime() const override { return m_info.duration; }
    int bitrate() const override { return m_info.rate * bitsPerSample * channels / 1000; }

    void seek(qint64 position) override
    {
        const auto ms = qBound<qint64>(0, position, m_info.duration);
        m_failed = !m_pcm.seek((ms * m_info.rate / 1000) * bytesPerFrame);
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
            qWarning() << "VGM: incomplete PCM frame";
            m_failed = true;
            size -= size % bytesPerFrame;
        }
        return size;
    }

private:
    bool start()
    {
        const auto cacheRoot = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
        const auto directory = QDir(cacheRoot).filePath(QStringLiteral("vgm"));
        const auto program = helperPath().toUtf8().toStdString();
        std::vector<std::string> args;
        for (const auto &argument : helperArguments(QStringLiteral("play"), m_path, m_loops, m_rom))
            args.push_back(argument.toUtf8().toStdString());

        if (!cacheRoot.isEmpty() && QDir().mkpath(directory) &&
            m_pcm.start(program, args, directory.toUtf8().toStdString(), debugEnabled()))
            return true;
        return m_pcm.start(program, args, QDir::tempPath().toUtf8().toStdString(),
                           debugEnabled());
    }

    QString m_path;
    QString m_rom;
    int m_loops = defaultLoops;
    TrackMetadata m_info;
    bool m_failed = false;
    pc98::PcmProcess m_pcm;
};

class VgmMetadataModel final : public MetaDataModel
{
public:
    explicit VgmMetadataModel(const TrackMetadata &metadata)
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

        const auto add = [&](const QString &label, const QString &value) {
            if (!value.isEmpty()) items << MetaDataItem(label, value.toHtmlEscaped());
        };
        add(QStringLiteral("Title (Japanese)"), m_data.titleJa);
        add(QStringLiteral("Album (Japanese)"), m_data.albumJa);
        add(QStringLiteral("Composer (Japanese)"), m_data.artistJa);
        add(QStringLiteral("System"), m_data.system);
        add(QStringLiteral("Sound chip"), m_data.chip);
        add(QStringLiteral("MBMUSic source revision"), m_data.mbmusRevision);
        add(QStringLiteral("VGM creator"), m_data.creator);
        if (m_data.loop > 0)
            items << MetaDataItem(QStringLiteral("VGM loop"), m_data.loop, QStringLiteral("ms"));
        return items;
    }

    QString coverPath() const override { return m_data.cover; }

private:
    TrackMetadata m_data;
};
}

bool VgmFactory::canDecode(QIODevice *input) const
{
    return isVgmHeader(input);
}

DecoderProperties VgmFactory::properties() const
{
    DecoderProperties result;
    result.name = tr("VGM / VGZ (PC-88/98, OPN/OPNA)");
    result.shortName = QStringLiteral("vgmopna");
    result.filters = {QStringLiteral("*.vgm"), QStringLiteral("*.VGM"),
                      QStringLiteral("*.vgz"), QStringLiteral("*.VGZ")};
    result.priority = -10;
    result.description = tr("VGM / VGZ music files");
    result.noInput = true;
    result.hasAbout = true;
    result.hasSettings = true;
    return result;
}

Decoder *VgmFactory::create(const QString &path, QIODevice *)
{
    return new DecoderVgm(path);
}

pc98::TrackList VgmFactory::createPlayList(const QString &path, TrackInfo::Parts parts,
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
        info.setValue(Qmmp::FORMAT_NAME, metadata.format);
        info.setValue(Qmmp::SAMPLERATE, metadata.rate);
        info.setValue(Qmmp::CHANNELS, channels);
        info.setValue(Qmmp::BITS_PER_SAMPLE, bitsPerSample);
        info.setValue(Qmmp::BITRATE, metadata.rate * bitsPerSample * channels / 1000);
    }
    return pc98::singleTrack(info);
}

MetaDataModel *VgmFactory::createMetaDataModel(const QString &path, bool)
{
    TrackMetadata metadata;
    return probe(path, loopCount(), rhythmDirectory(), metadata)
               ? new VgmMetadataModel(metadata) : nullptr;
}

QDialog *VgmFactory::createSettings(QWidget *parent)
{
    auto *dialog = new QDialog(parent);
    dialog->setWindowTitle(tr("VGM settings"));
    auto *form = new QFormLayout(dialog);

    auto *count = new QSpinBox(dialog);
    count->setRange(minLoops, maxLoops);
    count->setValue(loopCount());
    auto *rom = new QLineEdit(rhythmDirectory(), dialog);
    form->addRow(tr("Loop count"), count);
    pc98::addRhythmSettings(form, rom, dialog, false);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, dialog);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, dialog, [dialog, count, rom]() {
        QSettings settings;
        settings.setValue(QStringLiteral("VGM/loops"), count->value());
        settings.setValue(QStringLiteral("VGM/rhythm_dir"), rom->text().trimmed());
        dialog->accept();
    });
    connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::reject);
    return dialog;
}

void VgmFactory::showAbout(QWidget *parent)
{
    QMessageBox::about(parent, tr("VGM for Qmmp"),
        tr("VGM for Qmmp %1 — 98fmplayer / ymfm, GD3 and JSON metadata. GPL-2.0.\n\nDeveloped with the assistance of ChatGPT (OpenAI).")
            .arg(QStringLiteral(VGM_PLUGIN_VERSION)));
}

QString VgmFactory::translation() const
{
    return {};
}
