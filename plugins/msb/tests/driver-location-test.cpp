// SPDX-License-Identifier: GPL-2.0-only
#include "msb-driver-location.h"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QSettings>
#include <QTemporaryDir>
#include <QDebug>

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QTemporaryDir root;
    if (!root.isValid()) return 1;
    QCoreApplication::setOrganizationName("QmmpMsbTest");
    QCoreApplication::setApplicationName("driver-location");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, root.path());
    const QDir base(root.path());
    const auto album = base.filePath("Album");
    const auto local = base.filePath("Album/driver");
    const auto extra = base.filePath("Album/Extras");
    const auto nested = base.filePath("Album/Extras/nested");
    const auto shared = base.filePath("Shared driver");
    for (const auto &directory : {local, nested, shared}) {
        if (!QDir().mkpath(directory)) return 2;
    }
    const auto track = base.filePath("Album/Track.msb");
    if (msb::driverDirectory() != msb::defaultDriverDirectory()) return 3;
    QSettings settings;
    settings.setValue("MSB/driver_dir", shared);
    if (QDir::cleanPath(msb::driverDirectory()) != QDir::cleanPath(shared)) return 4;
    const auto candidates = msb::driverSearchDirectories(track, msb::driverDirectory());
    const QStringList expected{album, local, extra, shared};
    if (candidates != expected) {
        qCritical() << candidates << expected;
        return 5;
    }
    // A file of the correct length with the wrong hash must not be accepted.
    for (const auto &directory : {album, local, extra, shared}) {
        QFile wrong(QDir(directory).filePath("MbMus.CoM"));
        if (!wrong.open(QIODevice::WriteOnly) || wrong.write(QByteArray(7577, 'x')) != 7577) return 6;
        wrong.close();
        if (!msb::compatibleDriverInDirectory(directory).isEmpty()) return 7;
    }
    if (!msb::findDriver(track).isEmpty()) return 8;
    // Optional local integration test with a user-supplied compatible driver.
    // CI never distributes or downloads a driver.
    if (argc > 1) {
        const auto source = QString::fromLocal8Bit(argv[1]);
        for (const auto &directory : {album, local, extra, shared}) {
            if (!QFile::remove(QDir(directory).filePath("MbMus.CoM"))) return 10;
        }
        // Insert compatible copies in reverse search order.
        for (const auto &directory : {shared, extra, local, album}) {
            const auto target = QDir(directory).filePath("MbMus.CoM");
            if (!QFile::copy(source, target)) return 11;
            if (msb::findDriver(track) != target) return 12;
        }
    }
    settings.setValue("MSB/driver_dir", QStringLiteral("  "));
    if (msb::driverDirectory() != msb::defaultDriverDirectory()) return 9;
    qInfo() << "MSB driver lookup passed";
    return 0;
}
