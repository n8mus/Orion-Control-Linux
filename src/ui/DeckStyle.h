// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "ui/Theme.h"

namespace ttc {

// The look the decks under the pan share — the contest deck's (2026-10-18)
// and the CW deck's (2026-11-02): the sidebar boxes' dark navy (on the
// desktop's light palette it read washed out — the gray labels and the
// dupe / mult colours were drawn for a dark background). Typing is white
// in dark-blue fields, labels light blue, buttons light-blue letters that
// go white on blue when on (not bold: the F-key labels fill their
// fixed-width buttons). Widget-level sheets (dupe colours, refusal
// flashes, PRAC amber) still win over these rules.
inline constexpr const char* kDeckStyle =
    "QWidget#contestDeck, QWidget#cwDeck, QWidget#rttyDeck, QDialog#contestPane"
    " { background:#121921; }"
    "QWidget { color:#e8eef5; }"
    "QLabel { color:" CLR_TEXT "; background:transparent; }"
    "QLineEdit, QSpinBox { background:" CLR_FIELD "; color:#ffffff;"
    " border:1px solid " CLR_LINE "; border-radius:3px; padding:2px 4px;"
    " selection-background-color:" CLR_LIT "; }"
    "QLineEdit:focus, QSpinBox:focus { border:1px solid " CLR_ACCENT "; }"
    "QPushButton { background:" CLR_FIELD "; color:" CLR_LABEL "; border:1px solid " CLR_LINE ";"
    " border-radius:3px; padding:2px 2px; }"
    "QPushButton:hover { border-color:" CLR_HOVER "; }"
    "QPushButton:checked { background:" CLR_LIT "; color:#ffffff; border-color:" CLR_ACCENT "; }"
    "QPushButton:disabled { color:#4a5868; border-color:#222c38; }"
    "QPushButton:checked:disabled { background:#1f3a55; color:" CLR_LABEL "; }"
    "QPlainTextEdit, QTableWidget { background:#0e141b; color:#e8eef5;"
    " border:1px solid " CLR_LINE "; gridline-color:" CLR_LINE ";"
    " selection-background-color:" CLR_LIT "; }"
    "QHeaderView::section { background:" CLR_FIELD "; color:" CLR_LABEL "; border:0;"
    " border-right:1px solid " CLR_LINE "; padding:2px 4px; }"
    "QTableCornerButton::section { background:" CLR_FIELD "; border:0; }"
    "QScrollBar:vertical { background:#121921; width:12px; }"
    "QScrollBar::handle:vertical { background:" CLR_LINE "; border-radius:4px; min-height:20px; }"
    "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height:0; }";

} // namespace ttc
