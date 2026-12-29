// +--------------------------------------------------------------------------------------------------+
// | File:        commctrl.h                                                                          |
// | Description: What belongs to commctrl                                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
/* For the 16-bit resource compiler: Windows 95's control classes, which this program makes itself (flat/). */
#include <ver.h>
#define PROGRESS_CLASS "msctls_progress32"
#define WC_LISTVIEW "SysListView32"
#define WC_TABCONTROL "SysTabControl32"
#define LVS_ICON 0x0000
#define LVS_REPORT 0x0001
#define LVS_SINGLESEL 0x0004
#define LVS_SHOWSELALWAYS 0x0008
#define LVS_AUTOARRANGE 0x0100
#define LVS_NOSORTHEADER 0x8000
#define SS_BITMAP 0x000E
#define SS_ETCHEDHORZ 0x0010
#define SS_SUNKEN 0x1000
#define DS_3DLOOK 0x0004
#define DS_CENTER 0x0800
#define DS_NOFAILCREATE 0x0010
#define VOS__WINDOWS32 VOS__WINDOWS16
