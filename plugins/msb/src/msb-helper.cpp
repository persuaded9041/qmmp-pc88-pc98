// SPDX-License-Identifier: GPL-2.0-only
#include "msb-driver.h"
#include "helper-platform.h"
#include <QCryptographicHash>
#include <QFile>
#include <cstdio>
#include <stdexcept>

namespace {
QByteArray readFile(const char *path, qint64 maxSize)
{
    QFile file(QString::fromUtf8(path));
    if (!file.open(QIODevice::ReadOnly) || file.size() <= 0 || file.size() > maxSize)
        throw std::runtime_error("Invalid input file or size");
    auto data = file.readAll();
    if (data.size() != file.size()) throw std::runtime_error("Input read failed");
    return data;
}
msb::Bytes bytes(const QByteArray &data)
{
    const auto *start = reinterpret_cast<const uint8_t *>(data.constData());
    return {start, start+data.size()};
}
}
int pc98_helper_main(int argc, char **argv)
{
    try {
        if (argc == 2 && QByteArray(argv[1]) == "--self-test") {
            msb::Driver::selfTest();
            std::puts("MSB capture protocol passed");
            return 0;
        }
        if (argc != 4) throw std::runtime_error("Usage: qmmp-msb-helper DRIVER SONG OUTPUT");
        const auto driver = readFile(argv[1], 7577);
        if (driver.size() != 7577 || QCryptographicHash::hash(driver, QCryptographicHash::Sha256).toHex() != msb::driverHash)
            throw std::runtime_error("Unsupported MBMUS.COM revision (expected 1.02a)");
        msb::Driver capture(bytes(driver), bytes(readFile(argv[2], msb::maxFile-1)));
        auto data = capture.vgm(capture.run());
        QFile output(QString::fromUtf8(argv[3]));
        if (!output.open(QIODevice::WriteOnly | QIODevice::Truncate) ||
            output.write(reinterpret_cast<const char *>(data.data()), qint64(data.size())) != qint64(data.size()) ||
            !output.flush())
            throw std::runtime_error("Capture output write failed");
        return 0;
    } catch (const std::exception &error) {
        std::fprintf(stderr, "MBMUS: %s\n", error.what());
        return 1;
    }
}
