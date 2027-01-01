#include "updraft_version.h"
#include "CodeFragments.r"
#include "Processes.r"
#include "Menus.r"
#include "Dialogs.r"
#include "MacTypes.r"

#ifndef UPDRAFT_68K
/* mac_box.py puts the length of the program here, because packages follow it in the same fork. */
resource 'cfrg' (0) {
	{
		kPowerPCCFragArch, kIsCompleteCFrag, kNoVersionNum, kNoVersionNum, 256 * 1024, kNoAppSubFolder,
		kApplicationCFrag, kDataForkCFragLocator, kZeroOffset, kCFragGoesToEOF, "Updraft Installer"
	}
};
#endif

/* The program's own controls for Macs without Appearance: a jump to Classic::define, which fills in where to. */
data 'CDEF' (128) { $"4EF9 0000 0000" };

data 'UpIn' (0) { "Updraft Installer" };
resource 'FREF' (128) { 'APPL', 0, "" };
resource 'BNDL' (128) { 'UpIn', 0, { 'ICN#', { 0, 128 }, 'FREF', { 0, 128 } } };

resource 'MBAR' (128) { { 128, 129 }; };

resource 'MENU' (128) {
	128, textMenuProc, 0x7FFFFFFD, enabled, apple,
	{
		"About Updraft Installer\$C9", noIcon, noKey, noMark, plain;
		"-", noIcon, noKey, noMark, plain;
	}
};

resource 'MENU' (129) {
	129, textMenuProc, 0x7FFFFFFD, enabled, "File",
	{
		"Uninstall Updraft\$C9", noIcon, "U", noMark, plain;
		"-", noIcon, noKey, noMark, plain;
		"Quit", noIcon, "Q", noMark, plain;
	}
};

/* Says something on Macs without Appearance. */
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

resource 'vers' (1) { UPDRAFT_VERSION_MAJOR, UPDRAFT_VERSION_MINOR, release, 0x00, verUS, UPDRAFT_VERSION_TEXT, "Updraft Installer " UPDRAFT_VERSION_TEXT };

resource 'SIZE' (-1) {
	reserved, acceptSuspendResumeEvents, reserved, canBackground, doesActivateOnFGSwitch, backgroundAndForeground,
	dontGetFrontClicks, ignoreChildDiedEvents, is32BitCompatible, isHighLevelEventAware, localAndRemoteHLEvents,
	notStationeryAware, dontUseTextEditServices, reserved, reserved, reserved,
#ifdef UPDRAFT_68K
	3 * 1024 * 1024,
	2 * 1024 * 1024
#else
	8 * 1024 * 1024,
	6 * 1024 * 1024
#endif
};
