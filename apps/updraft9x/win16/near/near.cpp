// The 16-bit program: it asks Windows for memory, puts the 32-bit part of itself there and lets it work. That part calls Windows
// through _call16, and Windows calls it through the functions here. Open Watcom compiles it, which knows the C++ of the nineties: so cppherd
// leaves this folder alone.
#include "bridge.h"

#include <windows.h>
#include <ddeml.h>
#include <stdlib.h>
#include <toolhelp.h>
#include <string.h>

// Filled in when the program is put together (tools/win9x/pack16.py).
static char s_parts[48] = "UPDRAFT16-PARTS";

struct Parts
{
    char mark[16];
    unsigned long flatAt;
    unsigned long flatSize;
    unsigned long programAt;
    unsigned long programSize; // 0: the program is a file of its own beside this one
    char program[16];
};

long FAR PASCAL __export Window16(HWND window, UINT message, WPARAM w, LPARAM l)
{
    return Enter32(1, window, message, w, l);
}

BOOL FAR PASCAL __export Dialog16(HWND window, UINT message, WPARAM w, LPARAM l)
{
    return (BOOL)Enter32(2, window, message, w, l);
}

BOOL FAR PASCAL __export Each16(HWND window, LPARAM l)
{
    return (BOOL)Enter32(3, window, 0, 0, l);
}

HDDEDATA FAR PASCAL __export Dde16(UINT, UINT, HCONV, HSZ, HSZ, HDDEDATA, DWORD, DWORD)
{
    return 0;
}

static Ending s_endings[kEndings];
static int s_next;
typedef BOOL (FAR PASCAL *Find)(TASKENTRY FAR*, HTASK);
typedef BOOL (FAR PASCAL *Register)(HTASK, FARPROC, WORD);
typedef BOOL (FAR PASCAL *Unregister)(HTASK);
static Find s_find;

// Windows tells every task's end while that task is still there, and its exit code with it.
BOOL FAR PASCAL __export Ended16(WORD what, DWORD data)
{
    if (what == NFY_EXITTASK)
    {
        TASKENTRY entry;

        entry.dwSize = sizeof entry;
        s_endings[s_next].instance = s_find && s_find(&entry, GetCurrentTask()) ? entry.hInst : 0;
        s_endings[s_next].code = LOBYTE(LOWORD(data));
        s_endings[s_next].task = GetCurrentTask();
        s_next = (s_next + 1) % kEndings;
    }

    return FALSE;
}

static Boot s_boot;
static unsigned long s_block; // the memory's handle

// The 32-bit side is done and never comes back: its memory goes, and the program ends.
void FAR PASCAL __export Quit16(int code)
{
    Registers r;
    const Unregister unregister = (Unregister)GetProcAddress(GetModuleHandle("TOOLHELP"), "NOTIFYUNREGISTER");

    if (s_boot.endings && unregister)
    {
        unregister(0);
    }

    for (int i = 0; i < kSelectors; ++i)
    {
        FreeSelector(s_boot.pool[i]);
    }

    memset(&r, 0, sizeof r);
    r.ax = 0x502;
    r.si = HIWORD(s_block);
    r.di = LOWORD(s_block);
    Interrupt(0x31, &r);
    _lclose(s_boot.file);
    exit(code);
}

class Near
{
public:
    static int run(HINSTANCE self, const char* line, int show);

private:
    static void registers(Registers& r, unsigned ax, unsigned bx, unsigned cx, unsigned dx);
    static unsigned selector(unsigned long base, int code);
    static BOOL read(int file, unsigned long linear, unsigned long size);
    static int fail(const char* why);
    static int beside(char* name, const char* program);
};

// The program's own file: UPDUNIN.32 for UPDUNIN.EXE where there is one, else the one it was made for. `name` becomes the name the
// program knows itself by.
int Near::beside(char* name, const char* program)
{
    char path[144];

    lstrcpy(path, name);

    char* folder = strrchr(path, '\\');
    char* dot = strrchr(path, '.');

    if (!folder || !dot)
    {
        return -1;
    }

    lstrcpy(dot, ".32");

    const int own = _lopen(path, OF_READ | OF_SHARE_DENY_NONE);

    if (own >= 0)
    {
        return own;
    }

    lstrcpy(folder + 1, program);
    lstrcpy(name, path);
    return _lopen(path, OF_READ | OF_SHARE_DENY_NONE);
}

int Near::fail(const char* why)
{
    MessageBox(0, why, "Updraft", MB_OK | MB_ICONSTOP);
    return 1;
}

void Near::registers(Registers& r, unsigned ax, unsigned bx, unsigned cx, unsigned dx)
{
    memset(&r, 0, sizeof r);
    r.ax = ax;
    r.bx = bx;
    r.cx = cx;
    r.dx = dx;
    Interrupt(0x31, &r);
}

// Reaches everything from `base` on, and round the end of memory what lies before it.
unsigned Near::selector(unsigned long base, int code)
{
    Registers r;

    registers(r, 0, 0, 1, 0);

    const unsigned out = r.ax;

    registers(r, 7, out, HIWORD(base), LOWORD(base));
    registers(r, 9, out, code ? 0xc0fb : 0xc0f3, 0);
    registers(r, 8, out, 0xffff, 0xffff);
    return out;
}

BOOL Near::read(int file, unsigned long linear, unsigned long size)
{
    const unsigned kPart = 0x8000;
    const unsigned window = AllocSelector(SELECTOROF((void FAR*)s_parts));
    BOOL good = TRUE;

    SetSelectorLimit(window, 0xffff);

    while (size > 0 && good)
    {
        const unsigned part = size > kPart ? kPart : (unsigned)size;

        SetSelectorBase(window, linear);
        good = _lread(file, MAKELP(window, 0), part) == part;
        linear += part;
        size -= part;
    }

    FreeSelector(window);
    return good;
}

int Near::run(HINSTANCE self, const char* line, int show)
{
    Parts parts;
    char name[144];
    Registers r;

    memcpy(&parts, s_parts, sizeof parts);

    if (!(GetWinFlags() & WF_ENHANCED))
    {
        return fail("Updraft needs Windows in 386 enhanced mode.");
    }

    SetMessageQueue(64);
    GetModuleFileName(self, name, sizeof name);

    int file = _lopen(name, OF_READ | OF_SHARE_DENY_NONE);
    const unsigned long block = kFlatAt + parts.flatSize + 0x10000L;

    registers(r, 0x501, HIWORD(block), LOWORD(block), 0);

    if (file < 0 || (r.flags & 1))
    {
        return fail("There is too little memory for Updraft.");
    }

    const unsigned long linear = MAKELONG(r.cx, r.bx);

    s_block = MAKELONG(r.di, r.si);

    flatCode = selector(linear, 1);
    flatData = selector(linear, 0);
    flatFs = selector(linear, 0);
    _llseek(file, parts.flatAt, 0);

    if (!read(file, linear + kFlatAt, parts.flatSize))
    {
        return fail("This program is damaged. Copy it again.");
    }

    if (parts.programSize == 0)
    {
        _lclose(file);
        file = beside(name, parts.program);
    }

    if (file < 0)
    {
        return fail("A part of Updraft is missing. Install it again.");
    }

    Boot& b = s_boot;
    b.linear = linear;
    b.call16 = (void FAR*)call16;
    b.getProc = (void FAR*)GetProcAddress;
    b.interrupts = (void FAR*)Interrupt;
    b.setBase = (void FAR*)SetSelectorBase;
    b.window = (void FAR*)Window16;
    b.dialog = (void FAR*)MakeProcInstance((FARPROC)Dialog16, self);
    b.each = (void FAR*)MakeProcInstance((FARPROC)Each16, self);
    b.dde = (void FAR*)MakeProcInstance((FARPROC)Dde16, self);
    b.quit = (void FAR*)MakeProcInstance((FARPROC)Quit16, self);

    const HINSTANCE tools = LoadLibrary("TOOLHELP.DLL");
    Register listen = 0;

    if (tools >= HINSTANCE_ERROR)
    {
        listen = (Register)GetProcAddress(tools, "NOTIFYREGISTER");
        s_find = (Find)GetProcAddress(tools, "TASKFINDHANDLE");
    }

    if (listen && listen(0, MakeProcInstance((FARPROC)Ended16, self), NF_NORMAL))
    {
        b.endings = (void FAR*)s_endings;
    }

    b.kernel = GetModuleHandle("KERNEL");
    b.instance = self;
    b.data = SELECTOROF((void FAR*)&s_boot);
    b.fs = flatFs;
    b.file = file;
    b.show = show;
    b.programAt = parts.programAt;
    b.programSize = parts.programSize;
    b.windows = GetVersion();
    lstrcpyn(b.line, line, sizeof b.line);
    lstrcpyn(b.name, name, sizeof b.name);

    // the pointers of a call each go through one of these
    b.selectors = AllocSelector(SELECTOROF((void FAR*)s_parts));

    for (int i = 0; i < kSelectors; ++i)
    {
        b.pool[i] = i ? AllocSelector(SELECTOROF((void FAR*)s_parts)) : b.selectors;
        SetSelectorLimit(b.pool[i], 0xffff);
    }

    // it begins with the address of its door, and behind that, of the place for this
    const unsigned window = b.pool[0];

    SetSelectorBase(window, linear + kFlatAt);

    unsigned long FAR* head = (unsigned long FAR*)MAKELP(window, 0);
    const unsigned long door = head[0];
    const unsigned long place = head[1];

    SetSelectorBase(window, linear + place);
    _fmemcpy(MAKELP(window, 0), &b, sizeof b);
    Start32(door, kFlatAt - 16);
    return 0;
}

int PASCAL WinMain(HINSTANCE self, HINSTANCE, LPSTR line, int show)
{
    char own[128];

    lstrcpyn(own, line, sizeof own);
    return Near::run(self, own, show);
}
