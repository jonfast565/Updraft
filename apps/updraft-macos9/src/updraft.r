#include "CodeFragments.r"
#include "Processes.r"
#include "Menus.r"
#include "Windows.r"
#include "Dialogs.r"
#include "MacTypes.r"

#ifndef UPDRAFT_68K
/* As RetroPPCAPPL.r's, with a stack for the signature check and JSON: the usual 32 KB runs into the program's memory. */
resource 'cfrg' (0) {
	{
		kPowerPCCFragArch, kIsCompleteCFrag, kNoVersionNum, kNoVersionNum, 512 * 1024, kNoAppSubFolder,
		kApplicationCFrag, kDataForkCFragLocator, kZeroOffset, kCFragGoesToEOF, "Updraft"
	}
};
#endif

/* The program's own controls for Macs without Appearance: a jump to Classic::define, which fills in where to. */
data 'CDEF' (128) { $"4EF9 0000 0000" };

data 'UpDr' (0) { "Updraft" };
resource 'FREF' (128) { 'APPL', 0, "" };
resource 'BNDL' (128) { 'UpDr', 0, { 'ICN#', { 0, 128 }, 'FREF', { 0, 128 } } };

resource 'MBAR' (128) { { 128, 129, 130, 131 }; };

resource 'MENU' (128) {
	128, textMenuProc, 0x7FFFFFFD, enabled, apple,
	{
		"About Updraft\$C9", noIcon, noKey, noMark, plain;
		"-", noIcon, noKey, noMark, plain;
	}
};

resource 'MENU' (129) {
	129, textMenuProc, 0x7FFFFFF7, enabled, "File",
	{
		"Check Now", noIcon, "K", noMark, plain;
		"Update Now", noIcon, "U", noMark, plain;
		"Pause Updates", noIcon, noKey, noMark, plain;
		"-", noIcon, noKey, noMark, plain;
		"Quit", noIcon, "Q", noMark, plain;
	}
};

resource 'MENU' (130) {
	130, textMenuProc, 0x7FFFFF77, enabled, "Product",
	{
		"Install Now", noIcon, "I", noMark, plain;
		"Install in the Next Window", noIcon, noKey, noMark, plain;
		"Install Later\$C9", noIcon, noKey, noMark, plain;
		"-", noIcon, noKey, noMark, plain;
		"Skip This Version", noIcon, noKey, noMark, plain;
		"Offer It Again", noIcon, noKey, noMark, plain;
		"Channel\$C9", noIcon, noKey, noMark, plain;
		"-", noIcon, noKey, noMark, plain;
		"Install Again", noIcon, noKey, noMark, plain;
		"Roll Back\$C9", noIcon, noKey, noMark, plain;
	}
};

resource 'MENU' (131) {
	131, textMenuProc, 0x7FFFFFF7, enabled, "History",
	{
		"Everything", noIcon, noKey, noMark, plain;
		"Installs", noIcon, noKey, noMark, plain;
		"Problems", noIcon, noKey, noMark, plain;
		"-", noIcon, noKey, noMark, plain;
		"Copy", noIcon, "C", noMark, plain;
	}
};

resource 'DLOG' (129) {
	{ 0, 0, 130, 420 }, dBoxProc, invisible, noGoAway, 0, 129, "", alertPositionMainScreen
};

resource 'DITL' (129) {
	{
		{ 97, 336, 117, 406 }, Button { enabled, "OK" };
		{ 97, 254, 117, 324 }, Button { enabled, "Cancel" };
		{ 14, 14, 46, 406 }, StaticText { disabled, "" };
		{ 52, 17, 68, 403 }, EditText { enabled, "" };
		{ 75, 14, 91, 406 }, StaticText { disabled, "" };
	}
};

/* Asks, or says something, on Macs without Appearance. */
resource 'DLOG' (130) {
	{ 0, 0, 140, 400 }, dBoxProc, invisible, noGoAway, 0, 130, "", alertPositionMainScreen
};

resource 'DITL' (130) {
	{
		{ 107, 316, 127, 386 }, Button { enabled, "OK" };
		{ 107, 234, 127, 304 }, Button { enabled, "Cancel" };
		{ 12, 62, 44, 386 }, StaticText { disabled, "" };
		{ 50, 62, 98, 386 }, StaticText { disabled, "" };
		{ 14, 16, 46, 48 }, Icon { disabled, 1 };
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
#ifdef UPDRAFT_68K
	4 * 1024 * 1024,
	2 * 1024 * 1024
#else
	10 * 1024 * 1024,
	6 * 1024 * 1024
#endif
};

// The dialog above in the look of the system: its background and its text and button controls.
data 'dlgx' (129) { $"0000 0000 000B" };
