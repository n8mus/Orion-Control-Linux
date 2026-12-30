// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// Every QSettings name the code uses in more than one place. A name typed twice
// can be mistyped once, and then a setting silently fails to save or load.
// NEVER change a string here: it is what is stored on the operator's disk.

namespace ttc::key {

inline constexpr char ampEnabled[] = "amp/enabled";
inline constexpr char ampLimit[] = "amp/limit";

inline constexpr char asrOn[] = "asr/on";
inline constexpr char asrThreads[] = "asr/threads";

inline constexpr char audioVoiceMic[] = "audio/voiceMic";
inline constexpr char audioVoiceSpeech[] = "audio/voiceSpeech";

inline constexpr char bandReg[] = "band/%1/reg";
inline constexpr char band60Chan[] = "band/60/chan";

inline constexpr char clubEmail[] = "club/email";

inline constexpr char contestAddress[] = "contest/address";
inline constexpr char contestAutoCqSecs[] = "contest/autoCqSecs";
inline constexpr char contestCos[] = "contest/cos/%1";
inline constexpr char contestCurrentId[] = "contest/currentId";
inline constexpr char contestCutNumbers[] = "contest/cutNumbers";
inline constexpr char contestEsm[] = "contest/esm";
inline constexpr char contestEsmPhone[] = "contest/esmPhone";
inline constexpr char contestLastCatAssisted[] = "contest/lastCatAssisted";
inline constexpr char contestLastCatOp[] = "contest/lastCatOp";
inline constexpr char contestLastCatPower[] = "contest/lastCatPower";
inline constexpr char contestLastCatStation[] = "contest/lastCatStation";
inline constexpr char contestLastCatTx[] = "contest/lastCatTx";
inline constexpr char contestLastClub[] = "contest/lastClub";
inline constexpr char contestLocation[] = "contest/location";
inline constexpr char contestMacrosF3[] = "contest/macros/%1/%2/F%3";
inline constexpr char contestMgrGeom[] = "contest/mgrGeom";
inline constexpr char contestMultsNeededOnly[] = "contest/multsNeededOnly";
inline constexpr char contestOpname[] = "contest/opname";
inline constexpr char contestReadPt[] = "contest/readPt";
inline constexpr char contestSo2v[] = "contest/so2v";

inline constexpr char cqrlogLastOpenedLog[] = "cqrlog/LastOpenedLog";

inline constexpr char cwAttack[] = "cw/attack";
inline constexpr char cwAudioDev[] = "cw/audioDev";
inline constexpr char cwDecay[] = "cw/decay";
inline constexpr char cwDeep[] = "cw/deep";
inline constexpr char cwEngine[] = "cw/engine";
inline constexpr char cwFkeyF1[] = "cw/fkey/F%1";
inline constexpr char cwKeyer[] = "cw/keyer";
// The Omni over Ethernet keeps its own choice: "radio" there must not follow
// the operator to an Orion whose KEY jack has a WinKeyer in it.
inline constexpr char cwKeyerNet[] = "cw/keyerNet";
inline constexpr char cwLive[] = "cw/live";
inline constexpr char cwNr[] = "cw/nr";
inline constexpr char cwPitchHz[] = "cw/pitchHz";
inline constexpr char cwPort[] = "cw/port";
inline constexpr char cwRxDecode[] = "cw/rxDecode";
inline constexpr char cwRxRadio[] = "cw/rxRadio";
inline constexpr char cwSom[] = "cw/som";
inline constexpr char cwSquelch[] = "cw/squelch";
inline constexpr char cwWkManageMode[] = "cw/wk/manageMode";
inline constexpr char cwWord[] = "cw/word";
inline constexpr char cwWpm[] = "cw/wpm";

inline constexpr char digiTrackClicks[] = "digi/trackClicks";

inline constexpr char displayAvg[] = "display/avg";
inline constexpr char displayBackground[] = "display/background";
inline constexpr char displayBandplan[] = "display/bandplan";
inline constexpr char displayBigVfo[] = "display/bigVfo";
inline constexpr char displayCallsign[] = "display/callsign";
inline constexpr char displayClock[] = "display/clock";
inline constexpr char displayCursor[] = "display/cursor";
inline constexpr char displayCwZap[] = "display/cwZap";
inline constexpr char displayDecombHz[] = "display/decombHz";
inline constexpr char displayDssFloor[] = "display/dssFloor";
inline constexpr char displayDssGain[] = "display/dssGain";
inline constexpr char displayDssShadow[] = "display/dssShadow";
inline constexpr char displayDssSpan[] = "display/dssSpan";
inline constexpr char displayFftSmooth[] = "display/fftSmooth";
inline constexpr char displayFill[] = "display/fill";
inline constexpr char displayGpuPan[] = "display/gpuPan";
inline constexpr char displayGrid[] = "display/grid";
inline constexpr char displayLineWidth[] = "display/lineWidth";
inline constexpr char displayMapCustomPath[] = "display/mapCustomPath";
inline constexpr char displayMapDay[] = "display/mapDay";
inline constexpr char displayMapNight[] = "display/mapNight";
inline constexpr char displayMeterMode[] = "display/meterMode";
inline constexpr char displayMeterSource[] = "display/meterSource";
inline constexpr char displayMeterStyle[] = "display/meterStyle";
inline constexpr char displayPalette[] = "display/palette";
inline constexpr char displayPan3d[] = "display/pan3d";
inline constexpr char displayPanFps[] = "display/panFps";
inline constexpr char displayPeak[] = "display/peak";
inline constexpr char displayPrivileges[] = "display/privileges";
inline constexpr char displayRangeDb[] = "display/rangeDb";
inline constexpr char displayRefDb[] = "display/refDb";
inline constexpr char displayShipImagePath[] = "display/shipImagePath";
inline constexpr char displayShowVfoB[] = "display/showVfoB";
inline constexpr char displaySolar[] = "display/solar";
inline constexpr char displaySplit[] = "display/split";
inline constexpr char displayTrace[] = "display/trace";
inline constexpr char displayTraceStyle[] = "display/traceStyle";
inline constexpr char displayVoacap[] = "display/voacap";
inline constexpr char displayWfRef[] = "display/wfRef";
inline constexpr char displayWfSpeed[] = "display/wfSpeed";
inline constexpr char displayWfTime[] = "display/wfTime";

inline constexpr char dvrMicSource[] = "dvr/micSource";

inline constexpr char eqslNickname[] = "eqsl/nickname";
inline constexpr char eqslPassword[] = "eqsl/password";
inline constexpr char eqslUser[] = "eqsl/user";

inline constexpr char fdvMessage[] = "fdv/message";
inline constexpr char fdvTxLevelDb[] = "fdv/txLevelDb";

inline constexpr char freedvReport[] = "freedv/report";

inline constexpr char hrdIp[] = "hrd/ip";

inline constexpr char hrdlogCall[] = "hrdlog/call";
inline constexpr char hrdlogCode[] = "hrdlog/code";

inline constexpr char livePickupDb[] = "live/pickupDb";

inline constexpr char logCqrlogSyncId[] = "log/cqrlogSyncId";
inline constexpr char logPort[] = "log/port";

inline constexpr char lotwLogin[] = "lotw/login";
inline constexpr char lotwPassword[] = "lotw/password";
inline constexpr char lotwStation[] = "lotw/station";
inline constexpr char lotwTqslPassword[] = "lotw/tqslPassword";
inline constexpr char lotwTqslPath[] = "lotw/tqslPath";

inline constexpr char lp100aDevice[] = "lp100a/device";
inline constexpr char lp100aEnabled[] = "lp100a/enabled";

inline constexpr char meterDevice[] = "meter/device";
inline constexpr char meterEnabled[] = "meter/enabled";
inline constexpr char meterModel[] = "meter/model";

inline constexpr char n1mmIp[] = "n1mm/ip";

inline constexpr char panadapterMarkers[] = "panadapter/markers";

inline constexpr char qrzKey[] = "qrz/key";

inline constexpr char qtcQslOnSave[] = "qtc/qslOnSave";

inline constexpr char radioConnection[] = "radio/connection";
inline constexpr char radioDevice[] = "radio/device";
inline constexpr char radioDeviceOrion[] = "radio/deviceOrion";
inline constexpr char radioDeviceRemote[] = "radio/deviceRemote";
inline constexpr char radioDeviceSerial[] = "radio/deviceSerial";
inline constexpr char radioModel[] = "radio/model";
inline constexpr char radioNetPasscode[] = "radio/netPasscode";
inline constexpr char radioRemoteSpeaker[] = "radio/remoteSpeaker";
inline constexpr char radioRipSink[] = "radio/ripSink";
inline constexpr char radioRipVolume[] = "radio/ripVolume";
inline constexpr char radioLiveNet[] = "radio/liveNet";          // LIVE wanted over Ethernet
inline constexpr char radioLiveNetLevel[] = "radio/liveNetLevel";  // its line-in gain
inline constexpr char radioTripAudio[] = "radio/tripAudio";
inline constexpr char radioRipDigitalDb[] = "radio/ripDigitalDb";  // its level, dB
inline constexpr char radioRipDigitalSink[] = "radio/ripDigitalSink";
inline constexpr char radioTripSourceDigital[] = "radio/tripSourceDigital";
inline constexpr char radioTripSource[] = "radio/tripSource";

inline constexpr char rotorDevice[] = "rotor/device";
inline constexpr char rotorEnabled[] = "rotor/enabled";
inline constexpr char rotorMode[] = "rotor/mode";
inline constexpr char rotorPort[] = "rotor/port";
inline constexpr char rotorTrack[] = "rotor/track";

inline constexpr char rttyAfc[] = "rtty/afc";
inline constexpr char rttyBaud[] = "rtty/baud";
inline constexpr char rttyDiddle[] = "rtty/diddle";
inline constexpr char rttyFkeyF1[] = "rtty/fkey/F%1";
inline constexpr char rttyMark[] = "rtty/mark";
inline constexpr char rttyReverse[] = "rtty/reverse";
inline constexpr char rttyShift[] = "rtty/shift";
inline constexpr char rttySquelch[] = "rtty/squelch";
inline constexpr char rttyTxLevelDb[] = "rtty/txLevelDb";
inline constexpr char rttyUsos[] = "rtty/usos";

inline constexpr char sdrAntennaB[] = "sdr/antennaB";
inline constexpr char sdrAutoLna[] = "sdr/autoLna";
inline constexpr char sdrBroadcastNotch[] = "sdr/broadcastNotch";
inline constexpr char sdrGRdB[] = "sdr/gRdB";
inline constexpr char sdrLna[] = "sdr/lna";
inline constexpr char sdrNotchMode[] = "sdr/notchMode";
inline constexpr char sdrSmeterCalDb[] = "sdr/smeterCalDb";
inline constexpr char sdrTxAntFlip[] = "sdr/txAntFlip";
inline constexpr char sdrTxMon[] = "sdr/txMon";
inline constexpr char sdrTxMonHangS[] = "sdr/txMonHangS";

inline constexpr char sdrrxAgc[] = "sdrrx/agc";
inline constexpr char sdrrxAnf[] = "sdrrx/anf";
inline constexpr char sdrrxBoost[] = "sdrrx/boost";
inline constexpr char sdrrxCompMakeupDb[] = "sdrrx/compMakeupDb";
inline constexpr char sdrrxCompOn[] = "sdrrx/compOn";
inline constexpr char sdrrxCompRatio[] = "sdrrx/compRatio";
inline constexpr char sdrrxCompThrDb[] = "sdrrx/compThrDb";
inline constexpr char sdrrxEq[] = "sdrrx/eq";
inline constexpr char sdrrxEqProfile[] = "sdrrx/eqProfile";
inline constexpr char sdrrxEqProfileModified[] = "sdrrx/eqProfileModified";
inline constexpr char sdrrxGateFloorDb[] = "sdrrx/gateFloorDb";
inline constexpr char sdrrxGateOn[] = "sdrrx/gateOn";
inline constexpr char sdrrxGateThrDb[] = "sdrrx/gateThrDb";
inline constexpr char sdrrxMute[] = "sdrrx/mute";
inline constexpr char sdrrxNb[] = "sdrrx/nb";
inline constexpr char sdrrxNr[] = "sdrrx/nr";
inline constexpr char sdrrxOn[] = "sdrrx/on";
inline constexpr char sdrrxRade[] = "sdrrx/rade";
inline constexpr char sdrrxRnnoise[] = "sdrrx/rnnoise";
inline constexpr char sdrrxSnb[] = "sdrrx/snb";
inline constexpr char sdrrxVolumeDb[] = "sdrrx/volumeDb";

inline constexpr char setupDone[] = "setup/done";

inline constexpr char sidebarHidden[] = "sidebar/hidden";

inline constexpr char skimChannels[] = "skim/channels";
inline constexpr char skimEnabled[] = "skim/enabled";
inline constexpr char skimRtty[] = "skim/rtty";
inline constexpr char skimTelnetPort[] = "skim/telnetPort";

inline constexpr char spotsArea[] = "spots/area";
inline constexpr char spotsAreaCustomCty[] = "spots/areaCustomCty";
inline constexpr char spotsDx[] = "spots/dx";
inline constexpr char spotsEnabled[] = "spots/enabled";
inline constexpr char spotsFreedv[] = "spots/freedv";
inline constexpr char spotsFt8[] = "spots/ft8";
inline constexpr char spotsHost[] = "spots/host";
inline constexpr char spotsLogin[] = "spots/login";
inline constexpr char spotsNot1mmDupes[] = "spots/not1mmDupes";
inline constexpr char spotsPort[] = "spots/port";
inline constexpr char spotsPota[] = "spots/pota";
inline constexpr char spotsRtty[] = "spots/rtty";
inline constexpr char spotsWatch[] = "spots/watch";
inline constexpr char spotsWatchBeep[] = "spots/watchBeep";
inline constexpr char spotsWsjtx[] = "spots/wsjtx";

inline constexpr char stationAddrCity[] = "station/addrCity";
inline constexpr char stationAddrCountry[] = "station/addrCountry";
inline constexpr char stationAddrPostal[] = "station/addrPostal";
inline constexpr char stationAddrState[] = "station/addrState";
inline constexpr char stationAddress[] = "station/address";
inline constexpr char stationCallsign[] = "station/callsign";
inline constexpr char stationEmail[] = "station/email";
inline constexpr char stationGrid[] = "station/grid";
inline constexpr char stationName[] = "station/name";
inline constexpr char stationOpname[] = "station/opname";
inline constexpr char stationQth[] = "station/qth";
inline constexpr char stationUnits[] = "station/units";
inline constexpr char stationZip[] = "station/zip";

inline constexpr char swrAntennaByBand[] = "swr/antennaByBand/%1";
inline constexpr char swrAntennas[] = "swr/antennas";
inline constexpr char swrCurrentAntenna[] = "swr/currentAntenna";
inline constexpr char swrShow[] = "swr/show";
inline constexpr char swrSource[] = "swr/source";

inline constexpr char tuneCtun[] = "tune/ctun";
inline constexpr char tunePower[] = "tune/power";

inline constexpr char txEqDb[] = "tx/eqDb";
inline constexpr char txRolloffHz[] = "tx/rolloffHz";

inline constexpr char uiLayout[] = "ui/layout";

inline constexpr char upClubWritten[] = "up/club/written";
inline constexpr char upLotwQslFull[] = "up/lotw/qslFull";
inline constexpr char upLotwQslSince[] = "up/lotw/qslSince";
inline constexpr char upQrzwebPassword[] = "up/qrzweb/password";
inline constexpr char upQrzwebUser[] = "up/qrzweb/user";

inline constexpr char vkEq[] = "vk/eq";
inline constexpr char vkEqProfile[] = "vk/eqProfile";
inline constexpr char vkEqProfileModified[] = "vk/eqProfileModified";
inline constexpr char vkEqTarget[] = "vk/eqTarget";

inline constexpr char weatherLat[] = "weather/lat";
inline constexpr char weatherLon[] = "weather/lon";
inline constexpr char weatherTempUnit[] = "weather/tempUnit";
inline constexpr char weatherZipKey[] = "weather/zipKey";

inline constexpr char winkeyerPresets[] = "winkeyer/presets";

inline constexpr char winlinkWatch[] = "winlink/watch";

} // namespace ttc::key
