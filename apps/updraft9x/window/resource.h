// +--------------------------------------------------------------------------------------------------+
// | File:        resource.h                                                                          |
// | Description: Windows: the resource numbers of the old client's icons, menus, dialogs and         |
// |              commands.                                                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#define IDI_UPDRAFT 1
#define IDA_KEYS 2
#define IDR_MENU 3
#define IDD_MAIN 4
#define IDD_ASK 5
#define IDR_TRAY 6
#define IDD_SETTINGS 7
#define IDD_MAIN31 24          // Look::kOldDialog higher: the same before Windows 95
#define IDD_ASK31 25
#define IDD_SETTINGS31 27

// Menu commands; the buttons that do the same have the same number.
#define IDM_CHECK 101
#define IDM_UPDATE 102
#define IDM_ABOUT 103
#define IDM_INSTALL 104
#define IDM_NEXT_TAB 105
#define IDM_LAST_TAB 106
#define IDM_PAUSE 107
#define IDM_WINDOW 108
#define IDM_LATER 109
#define IDM_SKIP 110
#define IDM_UNSKIP 111
#define IDM_CHANNEL 112
#define IDM_AGAIN 113
#define IDM_BACK 114
#define IDM_ALL 115
#define IDM_INSTALLS 116
#define IDM_PROBLEMS 117
#define IDM_COPY 118
#define IDM_OPEN 119
#define IDM_EXIT 120
#define IDM_GET 121
#define IDM_ASK 122
#define IDM_REMOVE 123
#define IDM_FIND 124
#define IDM_ICONS 125
#define IDM_AS_LIST 126
#define IDM_BY_NAME 127        // to IDM_BY_STATE: in the order of legacy::Shelf::Column
#define IDM_BY_VERSION 128
#define IDM_BY_CATEGORY 129
#define IDM_BY_PUBLISHER 130
#define IDM_BY_STATE 131
#define IDM_SHOW_ALL 132
#define IDM_SETTINGS 133
#define IDM_HELP 134
#define IDM_SUBJECT 140        // and the next ones: in the order of HelpRequest::subjects()

#define IDC_LIST 201
#define IDC_DETAIL 202
#define IDC_TONE 203
#define IDC_TEXT 204
#define IDC_NOTES 205
#define IDC_PROGRESS 206
#define IDC_PROGRESS_ALL 213
#define IDC_TABS 207
#define IDC_STATUS 208
#define IDC_QUESTION 209
#define IDC_ANSWER 210
#define IDC_PROBLEM 211
#define IDC_SHELF 214
#define IDC_SEEK 215
#define IDC_SEEK_LABEL 216
#define IDC_ICONS 218
#define IDC_AS_LIST 219
#define IDC_ABOUT 220
#define IDC_PACKAGE 221
#define IDC_FIRST 222
#define IDC_FILTER 223          // and the next two: in the order of legacy::Shelf::By
#define IDC_FILTER_STATE 224
#define IDC_FILTER_PUBLISHER 225
#define IDC_ACT 226             // of the tabs This Computer and Programs
#define IDC_PLACE 227
#define IDC_VIEW 230            // to IDC_SAID: the settings
#define IDC_WHERE 231
#define IDC_SETTINGS 232
#define IDC_LABEL 233
#define IDC_CHECK 234
#define IDC_CHOICE 235
#define IDC_TYPED 236
#define IDC_SECRET 237
#define IDC_DO 238              // and the next two
#define IDC_SAID 241
#define IDC_JOIN 242
#define IDC_DISCARD 243
#define IDC_TAB 250             // and the next ones: before Windows 95, the pages in the order of legacy::Contents::Tab
