#include "updraft_version.h"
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

resource 'MBAR' (128) { { 128, 129, 130, 132, 131 }; };

resource 'MENU' (128) {
	128, textMenuProc, 0x7FFFFFFB, enabled, apple,
	{
		"About Updraft\$C9", noIcon, noKey, noMark, plain;
		"Updraft Help", noIcon, "?", noMark, plain;
		"-", noIcon, noKey, noMark, plain;
	}
};

/* Ask for Help opens the menu 136, which main.cpp fills. */
resource 'MENU' (129) {
	129, textMenuProc, 0x7FFFFD77, enabled, "File",
	{
		"Check Now", noIcon, "K", noMark, plain;
		"Update Now", noIcon, "U", noMark, plain;
		"Pause Updates", noIcon, noKey, noMark, plain;
		"-", noIcon, noKey, noMark, plain;
		"Find\$C9", noIcon, "F", noMark, plain;
		"End Program\$C9", noIcon, "E", noMark, plain;
		"Ask for Help", noIcon, "\$1B", "\$88", plain;
		"-", noIcon, noKey, noMark, plain;
		"Settings\$C9", noIcon, ";", noMark, plain;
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

/* The three with an arrow open menus of their own, 133 to 135, which main.cpp fills with what there is to choose. */
resource 'MENU' (132) {
	132, textMenuProc, 0x7FFFFFB7, enabled, "Software",
	{
		"Install", noIcon, noKey, noMark, plain;
		"Ask for It\$C9", noIcon, noKey, noMark, plain;
		"Remove\$C9", noIcon, noKey, noMark, plain;
		"-", noIcon, noKey, noMark, plain;
		"as Icons", noIcon, "1", noMark, plain;
		"as List", noIcon, "2", noMark, plain;
		"-", noIcon, noKey, noMark, plain;
		"Category", noIcon, "\$1B", "\$85", plain;
		"State", noIcon, "\$1B", "\$86", plain;
		"Publisher", noIcon, "\$1B", "\$87", plain;
		"Show All", noIcon, "L", noMark, plain;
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

resource 'DLOG' (131) {
	{ 0, 0, 178, 420 }, dBoxProc, invisible, noGoAway, 0, 131, "", alertPositionMainScreen
};

resource 'DITL' (131) {
	{
		{ 145, 336, 165, 406 }, Button { enabled, "OK" };
		{ 145, 254, 165, 324 }, Button { enabled, "Cancel" };
		{ 14, 14, 62, 406 }, StaticText { disabled, "" };
		{ 68, 17, 116, 403 }, EditText { enabled, "" };
		{ 123, 14, 139, 406 }, StaticText { disabled, "" };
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
		{ 107, 62, 127, 146 }, Button { enabled, "Other" };
	}
};

resource 'WIND' (128) {
	{ 42, 20, 444, 620 }, noGrowDocProc, invisible, goAway, 0, UPDRAFT_VERSION_NAME, centerMainScreen
};

resource 'vers' (1) { UPDRAFT_VERSION_MAJOR, UPDRAFT_VERSION_MINOR, release, 0x00, verUS, UPDRAFT_VERSION_TEXT, UPDRAFT_VERSION_NAME };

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

// The dialogs above in the look of the system: its background and its text and button controls.
data 'dlgx' (129) { $"0000 0000 000B" };
data 'dlgx' (131) { $"0000 0000 000B" };
