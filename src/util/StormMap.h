// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "net/LightningWatch.h"

namespace ttc {

// The storm map in the default browser: NOAA's radar and ground lightning
// maps (nowCOAST) around the station, with LightningWatch's own strikes on
// top. The page sits in the app's data folder and rereads strikes.js, which
// writeStrikes() keeps fresh while the console runs.
namespace StormMap {

void show(double lat, double lon, bool miles, const LightningWatch& watch);
void writeStrikes(const LightningWatch& watch);   // no-op until show()

} // namespace StormMap
} // namespace ttc
