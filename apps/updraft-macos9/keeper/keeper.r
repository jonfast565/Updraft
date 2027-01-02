#include "updraft_version.h"
#include "CodeFragments.r"
#include "Processes.r"
#include "MacTypes.r"

#ifndef UPDRAFT_68K
resource 'cfrg' (0) {
	{
		kPowerPCCFragArch, kIsCompleteCFrag, kNoVersionNum, kNoVersionNum, 64 * 1024, kNoAppSubFolder,
		kApplicationCFrag, kDataForkCFragLocator, kZeroOffset, kCFragGoesToEOF, "Updraft Keeper"
	}
};
#endif

data 'UpKp' (0) { "Updraft Keeper" };
resource 'FREF' (128) { 'APPL', 0, "" };
resource 'BNDL' (128) { 'UpKp', 0, { 'ICN#', { 0, 128 }, 'FREF', { 0, 128 } } };

resource 'vers' (1) { UPDRAFT_VERSION_MAJOR, UPDRAFT_VERSION_MINOR, release, 0x00, verUS, UPDRAFT_VERSION_TEXT, UPDRAFT_VERSION_NAME };

/* No window, no menus, no place in the list of applications. */
resource 'SIZE' (-1) {
	reserved, ignoreSuspendResumeEvents, reserved, canBackground, doesActivateOnFGSwitch, onlyBackground,
	dontGetFrontClicks, ignoreChildDiedEvents, is32BitCompatible, isHighLevelEventAware, onlyLocalHLEvents,
	notStationeryAware, dontUseTextEditServices, reserved, reserved, reserved,
	1024 * 1024,
	768 * 1024
};
