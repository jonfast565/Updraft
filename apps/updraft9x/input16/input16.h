// +--------------------------------------------------------------------------------------------------+
// | File:        input16.h                                                                           |
// | Description: Windows: the window messages between the 32-bit client and its 16-bit helper that   |
// |              moves mouse and keys.                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
// What updraft3.exe (src/InputHelper) and updinput.exe (updinput.S) say to each other, as window messages. #define
// only: the assembler reads it, too.
#define INPUT16_FILE "updinput.exe"
#define INPUT16_CLASS "UpdraftInput16"
#define INPUT16_VERSION 1
#define INPUT16_THERE 0x55700001   // the answer to INPUT16_SERVE; the others are answered with 1, or 0 for what is refused

#define INPUT16_SERVE 0x0401       // WM_USER + 1. wParam: the version; lParam: the window it works for. When that is gone, so is the helper
#define INPUT16_MOUSE 0x0402       // wParam: one of MOUSE_EVENT's flags; lParam: x and y in 65536ths of the screen, 0 for a button
#define INPUT16_KEY 0x0403         // wParam: the virtual key, and the two flags below; lParam: the scan code
#define INPUT16_UP 0x8000
#define INPUT16_EXTENDED 0x0100
