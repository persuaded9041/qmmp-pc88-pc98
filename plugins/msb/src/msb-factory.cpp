// SPDX-License-Identifier: GPL-2.0-only
#include "msb-factory.h"
#include "rhythm-settings.h"
#include "vgm-metadata.h"
#include "msb-capture.h"
#include "msb-driver-location.h"
#include "vgm-format.h"
#include "pcm-process.h"

#include <QDebug>
#include <QMutexLocker>
#include <QRunnable>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QStandardPaths>
#include <QFormLayout>
#include <QLineEdit>
#include <QMessageBox>
#include <QSettings>
#include <QSpinBox>
#ifdef MSB_NATIVE_BACKEND
#include <QComboBox>
#endif
#include <qmmp/metadatamodel.h>

namespace {
using namespace vgm;

class DecoderMsb final : public Decoder
{
public:
    explicit DecoderMsb(const QString &path) : m_path(path) {}

    bool initialize() override
    {
        m_loops = msb::loopCount();
        m_rom = msb::rhythmDirectory();
        if (!msb::probe(m_path, m_loops, m_rom, m_info, &m_renderPath))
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
            qWarning() << "MBMUS: incomplete PCM frame";
            m_failed = true;
            size -= size % bytesPerFrame;
        }
        return size;
    }

private:
    bool start()
    {
        const auto cacheRoot = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
        const auto directory = QDir(cacheRoot).filePath(QStringLiteral("msb-pcm"));
        const auto program = helperPath().toUtf8().toStdString();
        std::vector<std::string> args;
        const auto arguments = helperArguments(QStringLiteral("play-msb"), m_renderPath, m_loops, m_rom);
        for (const auto &argument : arguments)
            args.push_back(argument.toUtf8().toStdString());

        if (!cacheRoot.isEmpty() && QDir().mkpath(directory) &&
            m_pcm.start(program, args, directory.toUtf8().toStdString(), debugEnabled()))
            return true;
        return m_pcm.start(program, args, QDir::tempPath().toUtf8().toStdString(),
                           debugEnabled());
    }

    QString m_path;
    QString m_renderPath;
    QString m_rom;
    int m_loops = defaultLoops;
    TrackMetadata m_info;
    bool m_failed = false;
    pc98::PcmProcess m_pcm;
};

class MsbMetadataModel final : public MetaDataModel
{
public:
    MsbMetadataModel(const TrackMetadata &metadata, const QString &driverRevision)
        : MetaDataModel(true), m_data(metadata), m_driverRevision(driverRevision) {}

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
        add(QStringLiteral("MBMUSic driver revision"), m_driverRevision);
        if (m_data.loop > 0)
            items << MetaDataItem(QStringLiteral("MBMUS loop"), m_data.loop, QStringLiteral("ms"));
        return items;
    }

    QString coverPath() const override { return m_data.cover; }

private:
    TrackMetadata m_data;
    QString m_driverRevision;
};
}

MsbFactory::MsbFactory()
{
    m_capturePool.setMaxThreadCount(2);
}

MsbFactory::~MsbFactory()
{
    // Drop queued tasks and join active workers before unloading the module.
    m_capturePool.clear();
    m_capturePool.waitForDone();
}

void MsbFactory::scheduleCapture(const QString &path, const QString &key)
{
    QMutexLocker lock(&m_captureMutex);
    // Keep a bounded, deduplicated queue. Playback can capture on demand
    // even when a large import exceeds this queue.
    if (m_pendingCaptures.contains(key) || m_pendingCaptures.size() >= 64) return;
    m_pendingCaptures.insert(key);
    m_capturePool.start(QRunnable::create([this, path, key]() {
        msb::capture(path);
        QMutexLocker lock(&m_captureMutex);
        m_pendingCaptures.remove(key);
    }));
}

bool MsbFactory::canDecode(QIODevice *input) const
{
    return msb::isHeader(input);
}

DecoderProperties MsbFactory::properties() const
{
    DecoderProperties result;
    result.name = tr("MBMUSic (PC-98)");
    result.shortName = QStringLiteral("msb");
    result.filters = {QStringLiteral("*.msb"), QStringLiteral("*.MSB")};
    result.priority = -10;
    result.description = tr("MBMUSic music files");
    result.noInput = true;
    result.hasAbout = true;
    result.hasSettings = true;
    return result;
}

Decoder *MsbFactory::create(const QString &path, QIODevice *)
{
    return new DecoderMsb(path);
}

pc98::TrackList MsbFactory::createPlayList(const QString &path, TrackInfo::Parts parts,
                                            QStringList *)
{
    TrackMetadata metadata;
    QString pendingCacheKey;
    if (!msb::probe(path, msb::loopCount(), msb::rhythmDirectory(), metadata, nullptr,
                    &pendingCacheKey))
        return {};
    if (!pendingCacheKey.isEmpty()) scheduleCapture(path, pendingCacheKey);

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

MetaDataModel *MsbFactory::createMetaDataModel(const QString &path, bool)
{
    TrackMetadata metadata;
    QString driverRevision;
    return msb::probe(path, msb::loopCount(), msb::rhythmDirectory(), metadata,
                      nullptr, nullptr, &driverRevision)
               ? new MsbMetadataModel(metadata, driverRevision) : nullptr;
}

QDialog *MsbFactory::createSettings(QWidget *parent)
{
    auto *dialog = new QDialog(parent);
    dialog->setWindowTitle(tr("MBMUSic settings"));
    auto *form = new QFormLayout(dialog);

    auto *count = new QSpinBox(dialog);
    count->setRange(minLoops, maxLoops);
    count->setValue(msb::loopCount());
    auto *rom = new QLineEdit(msb::rhythmDirectory(), dialog);
    form->addRow(tr("Loop count"), count);
#ifdef MSB_NATIVE_BACKEND
    auto *revision = new QComboBox(dialog);
    revision->addItems({QStringLiteral("1.02a"), QStringLiteral("1.03"), QStringLiteral("1.06"), QStringLiteral("1.01b"),
                        QStringLiteral("0.86a"), QStringLiteral("0.86")});
    auto *chip = new QComboBox(dialog);
    chip->addItem(tr("YM2608 (OPNA)"), QStringLiteral("opna"));
    chip->addItem(tr("YM2203 (OPN)"), QStringLiteral("opn"));
    QSettings current;
    revision->setCurrentIndex(qMax(0, revision->findText(current.value("MSB/revision", "1.02a").toString())));
    chip->setCurrentIndex(qMax(0, chip->findData(current.value("MSB/chip", "opna"))));
    form->addRow(tr("Driver revision"), revision);
    form->addRow(tr("Chip"), chip);
#else
    auto *driverDir = new QLineEdit(msb::driverDirectory(), dialog);
    auto *driverRow = new QWidget(dialog);
    auto *driverLayout = new QHBoxLayout(driverRow);
    driverLayout->setContentsMargins(0, 0, 0, 0);
    driverLayout->addWidget(driverDir);
    auto *browseDriver = new QPushButton(tr("Browse..."), driverRow);
    driverLayout->addWidget(browseDriver);
    form->addRow(tr("MBMUS.COM directory"), driverRow);
    auto *driverHint = new QLabel(dialog);
    driverHint->setWordWrap(true);
    form->addRow(driverHint);
    const auto refreshDriver = [driverDir, driverHint] {
        const auto selected = driverDir->text().trimmed();
        const auto directory = selected.isEmpty() ? msb::defaultDriverDirectory() : selected;
        const auto valid = !msb::compatibleDriverInDirectory(directory).isEmpty();
        driverHint->setText(tr("The track folder and its immediate subfolders take priority. "
                              "Otherwise, this directory is searched for MBMUS.COM (revision 1.02a).") +
                            QStringLiteral("\n") +
                            (valid ? tr("Compatible driver found.") : tr("Driver not found or incompatible.")));
    };
    QObject::connect(driverDir, &QLineEdit::textChanged, dialog, refreshDriver);
    QObject::connect(browseDriver, &QPushButton::clicked, dialog, [dialog, driverDir] {
        const auto directory = QFileDialog::getExistingDirectory(dialog,
            tr("Select MBMUS.COM directory"), driverDir->text());
        if (!directory.isEmpty()) driverDir->setText(directory);
    });
    refreshDriver();
#endif
    pc98::addRhythmSettings(form, rom, dialog, false);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, dialog);
    form->addRow(buttons);
#ifdef MSB_NATIVE_BACKEND
    connect(buttons, &QDialogButtonBox::accepted, dialog, [dialog, count, rom, revision, chip]() {
#else
    connect(buttons, &QDialogButtonBox::accepted, dialog, [dialog, count, rom, driverDir]() {
#endif
        QSettings settings;
        settings.setValue(QStringLiteral("MSB/loops"), count->value());
        settings.setValue(QStringLiteral("MSB/rhythm_dir"), rom->text().trimmed());
#ifdef MSB_NATIVE_BACKEND
        settings.setValue(QStringLiteral("MSB/revision"), revision->currentText());
        settings.setValue(QStringLiteral("MSB/chip"), chip->currentData());
#else
        settings.setValue(QStringLiteral("MSB/driver_dir"), driverDir->text().trimmed());
#endif
        dialog->accept();
    });
    connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::reject);
    return dialog;
}

void MsbFactory::showAbout(QWidget *parent)
{
    QMessageBox::about(parent, tr("MBMUSic for Qmmp"),
#ifdef MSB_NATIVE_BACKEND
        tr("MBMUSic for Qmmp %1. Native sequencing via libmbmus and rendering via ymfm. GPL-2.0.")
#else
        tr("MBMUSic for Qmmp %1 — original driver via Unicorn, OPNA rendering via ymfm. GPL-2.0.\n\nDeveloped with the assistance of ChatGPT (OpenAI).")
#endif
            .arg(QStringLiteral(MSB_PLUGIN_VERSION)));
}

QString MsbFactory::translation() const
{
    return {};
}
