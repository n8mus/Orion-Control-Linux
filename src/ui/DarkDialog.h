// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "ui/Theme.h"
#include <QString>

namespace ttc {

// The console's dark dialog look (the tuner dialogs' and the QTC window's),
// one sheet for every plain QDialog / QMessageBox in the contest panels.
inline QString darkDialogCss() {
    return QStringLiteral(
        "QDialog, QMessageBox { background: #11161d; }"
        "QLabel, QCheckBox, QRadioButton, QGroupBox { color: " CLR_TEXT "; }"
        "QGroupBox { border: 1px solid " CLR_LINE "; margin-top: 8px; padding-top: 8px; }"
        "QGroupBox::title { subcontrol-origin: margin; left: 8px; color: " CLR_LABEL "; }"
        "QLineEdit, QSpinBox, QDoubleSpinBox, QComboBox, QTextEdit,"
        " QPlainTextEdit, QListWidget { background: " CLR_FIELD "; color: #e8eef5;"
        " border: 1px solid " CLR_LINE "; padding: 3px 6px;"
        " selection-background-color: #3a4a5c; selection-color: #ffffff; }"
        "QComboBox QAbstractItemView { background: " CLR_FIELD "; color: #e8eef5;"
        " selection-background-color: " CLR_LIT "; }"
        "QPushButton { background: " CLR_FIELD "; color: " CLR_TEXT "; border: 1px solid"
        " " CLR_LINE "; padding: 4px 10px; }"
        "QPushButton:hover { background: #243040; }"
        "QPushButton:default { border-color: " CLR_LIT "; }"
        "QPushButton:disabled { color: #4a5868; }"
        "QTableWidget { background: #0b1016; color: " CLR_TEXT "; border: 1px"
        " solid " CLR_LINE "; gridline-color: " CLR_FIELD ";"
        " selection-background-color: " CLR_LIT "; selection-color: #ffffff; }"
        "QHeaderView::section { background: " CLR_FIELD "; color: " CLR_LABEL ";"
        " border: none; padding: 3px 8px; font-weight: bold; }"
        "QTableCornerButton::section { background: " CLR_FIELD "; border: none; }");
}

} // namespace ttc
