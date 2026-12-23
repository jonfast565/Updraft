#include "CodeFragments.r"
#include "Processes.r"
#include "Menus.r"
#include "Windows.r"
#include "MacTypes.r"

/* As RetroPPCAPPL.r's, with a stack for the signature check and JSON: the usual 32 KB runs into the program's memory. */
resource 'cfrg' (0) {
	{
		kPowerPCCFragArch, kIsCompleteCFrag, kNoVersionNum, kNoVersionNum, 512 * 1024, kNoAppSubFolder,
		kApplicationCFrag, kDataForkCFragLocator, kZeroOffset, kCFragGoesToEOF, "Updraft"
	}
};

data 'UpDr' (0) { "Updraft" };
resource 'FREF' (128) { 'APPL', 0, "" };
resource 'BNDL' (128) { 'UpDr', 0, { 'ICN#', { 0, 128 }, 'FREF', { 0, 128 } } };

resource 'MBAR' (128) { { 128, 129 }; };

resource 'MENU' (128) {
	128, textMenuProc, 0x7FFFFFFD, enabled, apple,
	{
		"About Updraft…", noIcon, noKey, noMark, plain;
		"-", noIcon, noKey, noMark, plain;
	}
};

resource 'MENU' (129) {
	129, textMenuProc, 0x7FFFFFF7, enabled, "File",
	{
		"Check Now", noIcon, "K", noMark, plain;
		"Install Now", noIcon, "I", noMark, plain;
		"Update Now", noIcon, "U", noMark, plain;
		"-", noIcon, noKey, noMark, plain;
		"Quit", noIcon, "Q", noMark, plain;
	}
};

resource 'WIND' (128) {
	{ 42, 20, 466, 620 }, noGrowDocProc, invisible, goAway, 0, "Updraft", centerMainScreen
};

resource 'vers' (1) { 0x00, 0x10, release, 0x00, verUS, "0.1.0", "Updraft 0.1.0" };

resource 'SIZE' (-1) {
	reserved, acceptSuspendResumeEvents, reserved, canBackground, doesActivateOnFGSwitch, backgroundAndForeground,
	dontGetFrontClicks, ignoreChildDiedEvents, is32BitCompatible, isHighLevelEventAware, localAndRemoteHLEvents,
	notStationeryAware, dontUseTextEditServices, reserved, reserved, reserved,
	10 * 1024 * 1024,
	6 * 1024 * 1024
};
