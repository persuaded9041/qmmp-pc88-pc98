// SPDX-License-Identifier: GPL-2.0-only
#pragma once
#include <QString>
#include <QStringList>

namespace msb {
QString defaultDriverDirectory();
QString driverDirectory();
QString compatibleDriverInDirectory(const QString &directory);
QStringList driverSearchDirectories(const QString &track, const QString &fallback);
QString findDriver(const QString &track);
}
