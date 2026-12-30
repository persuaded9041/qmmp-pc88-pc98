// SPDX-License-Identifier: GPL-2.0-only
#pragma once
#include "plugin-platform.h"
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QWidget>

namespace pc98 {
inline void addRhythmSettings(QFormLayout *form, QLineEdit *edit, QWidget *parent, bool wavFallback)
{
    auto *row = new QWidget(parent);
    auto *layout = new QHBoxLayout(row);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(edit);
    auto *browse = new QPushButton(QObject::tr("Browse..."), row);
    layout->addWidget(browse);
    QObject::connect(browse, &QPushButton::clicked, parent, [edit, parent] {
        const auto dir = QFileDialog::getExistingDirectory(parent,
            QObject::tr("Select YM2608 rhythm ROM folder"), edit->text());
        if (!dir.isEmpty()) edit->setText(dir);
    });
    form->addRow(QObject::tr("YM2608 rhythm ROM directory"), row);
    auto *hint = new QLabel(parent);
    hint->setWordWrap(true);
    form->addRow(hint);
    auto refresh = [hint, edit, wavFallback] {
        const auto directory = edit->text().trimmed();
        QString text = QObject::tr("Place ym2608_adpcm_rom.bin (8192 bytes) in this folder. "
                                   "Without rhythm data, YM2608 hardware drums are silent.");
        if (wavFallback)
            text += QObject::tr(" PMD also supports the original 2608_*.WAV sample set.");
        text += QStringLiteral("\n") + (!directory.isEmpty() && hasRhythmRom(directory)
            ? QObject::tr("ROM found (correct file size).")
            : QObject::tr("ROM not found or wrong size."));
        hint->setText(text);
    };
    QObject::connect(edit, &QLineEdit::textChanged, parent, refresh);
    refresh();
}
}
