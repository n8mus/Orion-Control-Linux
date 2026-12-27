// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// The console's palette and shared style-sheet pieces: change a color here and
// it changes everywhere. These are macros because C++ joins neighbouring
// string literals ("color: " CLR_TEXT ";"), so a mistyped name fails to build.

#define CLR_PANEL    "#141b24"   // panel and dialog background
#define CLR_FIELD    "#1c2430"   // buttons, entry fields
#define CLR_LINE     "#2a3644"   // borders, slider grooves
#define CLR_EDGE     "#3a4a5e"   // stronger border
#define CLR_HOVER    "#4a5a6e"   // border under the pointer
#define CLR_TEXT     "#c8d4e0"
#define CLR_BRIGHT   "#dde7f0"   // emphasized text
#define CLR_LABEL    "#8fa3b8"
#define CLR_HINT     "#8798a8"
#define CLR_LIT      "#2b5c8a"   // a button that is on
#define CLR_LIT_EDGE "#3d7ab6"
#define CLR_HANDLE   "#6aa5d8"   // slider handles
#define CLR_ACCENT   "#5db2f0"   // VFO B blue
#define CLR_AMBER    "#e8b04a"

// Right-click menus. Set it on EVERY QMenu whose parent has a stylesheet: the
// menu inherits the parent's light text but keeps the desktop's own
// background, white on white on a light theme (live-found 2026-12-26).
#define CSS_MENU \
    "QMenu { background:" CLR_FIELD "; color:" CLR_BRIGHT "; border:1px solid " CLR_EDGE "; }" \
    "QMenu::item:selected { background:" CLR_LIT "; color:#ffffff; }" \
    "QMenu::item:disabled { color:" CLR_HOVER "; }"
#define CSS_HINT "color:" CLR_HINT "; font-size:10px;"

// Sliders in three sizes; the medium one takes its handle color.
#define CSS_SLIDER_SMALL \
    "QSlider::groove:horizontal { height: 4px; background: " CLR_LINE "; border-radius: 2px; }" \
    "QSlider::handle:horizontal { width: 12px; margin: -5px 0; border-radius: 6px;" \
    " background: " CLR_HANDLE "; }"
#define CSS_SLIDER_MEDIUM(handle) \
    "QSlider::groove:horizontal { height: 5px; background: " CLR_LINE "; border-radius: 2px; }" \
    "QSlider::handle:horizontal { width: 14px; margin: -5px 0; border-radius: 7px;" \
    " background: " handle "; }"
#define CSS_SLIDER_LARGE \
    "QSlider::groove:horizontal { height: 6px; background: " CLR_LINE "; border-radius: 3px; }" \
    "QSlider::handle:horizontal { width: 18px; margin: -7px 0; border-radius: 9px;" \
    " background: " CLR_HANDLE "; }"
