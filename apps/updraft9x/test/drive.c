/* DRIVE.EXE shell FILE.EXE: that is the shell from now on.
   DRIVE.EXE [class:NAME] step...: a person at Windows 95, for the tests of the window, or of the one of that class. ID is a control's number in window/resource.h.
   wait:MS   until:MS,ID,TEXT (waits until a control's text has TEXT in it, at most so long)   press:ID (a button, with the mouse)   key:CODE,ID (a virtual key, as in 40 for down)   shot:FILE.BMP (the whole
   screen)   says:ID (prints its text)   close   menu:ID (a menu command)   text:ID,TEXT (typed into a field)   pick:ID,N (in a list that opens)   yes (to the open question)   ask:TEXT (into the open question)   no (cancels it)   write:CLASS,TEXT (into another program's editor, not saved)   there:CLASS (whether that program runs)   kill:CLASS (ends that program by force)   dialog (from here on in the one that is open)   window (in the main one again)   tray:N (a left or right click on the icon: 0x202, 0x205 as 514, 517) */
#include "../window/resource.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

static HWND updraft(const char* kind)
{
    int i;
    for (i = 0; i < 300; ++i)
    {
        HWND window = FindWindowA(kind, NULL);
        if (window)
        {
            return window;
        }

        Sleep(100);
    }

    return NULL;
}

/* The open question: of the program's dialogs, the only one that is not waiting for another. */
struct Search
{
    DWORD process;
    HWND found;
};

static BOOL CALLBACK isAsked(HWND w, LPARAM l)
{
    struct Search* search = (struct Search*)l;
    char kind[32] = "";
    DWORD process = 0;

    GetWindowThreadProcessId(w, &process);
    GetClassNameA(w, kind, sizeof kind);

    if (process != search->process || strcmp(kind, "#32770") || !IsWindowVisible(w) || !IsWindowEnabled(w))
    {
        return TRUE;
    }

    search->found = w;
    return FALSE;
}

static HWND asked(HWND main)
{
    struct Search search =
    {
        0,
        NULL
    };

    GetWindowThreadProcessId(main, &search.process);
    EnumWindows(isAsked, (LPARAM)&search);

    if (!search.found)
    {
        puts("no question");
    }

    return search.found;
}

/* With 256 colours, the numbers mean what the screen shows now. */
static void takeColours(HDC screen, HDC dc)
{
    struct
    {
        WORD version;
        WORD count;
        PALETTEENTRY entries[256];
    } p = { 0x300, 256, { { 0, 0, 0, 0 } } };

    GetSystemPaletteEntries(screen, 0, 256, p.entries);
    SelectPalette(dc, CreatePalette((LOGPALETTE*)&p), FALSE);
    RealizePalette(dc);
}

static int shot(const char* file)
{
    HDC screen = GetDC(NULL);
    HDC dc = CreateCompatibleDC(screen);
    int w = GetSystemMetrics(SM_CXSCREEN);
    int h = GetSystemMetrics(SM_CYSCREEN);
    int stride = (w * 3 + 3) / 4 * 4;
    HBITMAP picture = CreateCompatibleBitmap(screen, w, h);
    HGDIOBJ old = SelectObject(dc, picture);
    BITMAPINFOHEADER info;
    BITMAPFILEHEADER head;
    char* bytes = malloc(stride * h);
    FILE* otherFile = fopen(file, "wb");

    if (!otherFile || !bytes)
    {
        return 1;
    }

    BitBlt(dc, 0, 0, w, h, screen, 0, 0, SRCCOPY);
    SelectObject(dc, old);
    memset(&info, 0, sizeof info);
    info.biSize = sizeof info;
    info.biWidth = w;
    info.biHeight = h;
    info.biPlanes = 1;
    info.biBitCount = 24;
    info.biSizeImage = stride * h;

    if (GetDeviceCaps(screen, RASTERCAPS) & RC_PALETTE)
    {
        takeColours(screen, dc);
    }

    GetDIBits(dc, picture, 0, h, bytes, (BITMAPINFO*)&info, DIB_RGB_COLORS);
    memset(&head, 0, sizeof head);
    head.bfType = 0x4d42;
    head.bfOffBits = sizeof head + sizeof info;
    head.bfSize = head.bfOffBits + info.biSizeImage;
    fwrite(&head, sizeof head, 1, otherFile);
    fwrite(&info, sizeof info, 1, otherFile);
    fwrite(bytes, 1, stride * h, otherFile);
    return fclose(otherFile);
}

/* What the steps are done to. */
struct Drive
{
    HWND main;
    HWND window; /* the main one, or the dialog that is open */
};

static BOOL doWait(struct Drive* drive, const char* with)
{
    (void)drive;
    Sleep(atoi(with));
    return TRUE;
}

/* A slow computer takes longer, and a page that never comes is said. */
static BOOL doUntil(struct Drive* drive, const char* with)
{
    int left;
    int id;
    int at = 0;
    char text[1024] = "";

    if (sscanf(with, "%d,%d,%n", &left, &id, &at) != 2 || !at)
    {
        return FALSE;
    }

    for (; left > 0; left -= 250)
    {
        SendMessageA(GetDlgItem(drive->window, id), WM_GETTEXT, sizeof text, (LPARAM)text);

        if (strstr(text, with + at))
        {
            return TRUE;
        }

        Sleep(250);
    }

    printf("never until:%s\n", with);
    return TRUE;
}

static BOOL doDialog(struct Drive* drive, const char* with)
{
    (void)with;
    drive->window = GetLastActivePopup(drive->main);

    if (drive->window == drive->main)
    {
        puts("no dialog");
    }

    return TRUE;
}

static BOOL doWindow(struct Drive* drive, const char* with)
{
    (void)with;
    drive->window = drive->main;
    return TRUE;
}

static BOOL doKey(struct Drive* drive, const char* with)
{
    int code;
    int id;
    HWND to;

    if (sscanf(with, "%d,%d", &code, &id) != 2)
    {
        return FALSE;
    }

    to = GetDlgItem(drive->window, id);

    if (!to && id == IDC_TABS && code == VK_RIGHT) /* before Windows 95 they are buttons */
    {
        PostMessageA(drive->window, WM_COMMAND, IDM_NEXT_TAB, 0);
        Sleep(500);
        return TRUE;
    }

    if (code >= VK_END && code <= VK_DOWN) /* returns once the list has moved, however slow the machine is */
    {
        SendMessageA(to, WM_KEYDOWN, code, 0);
        SendMessageA(to, WM_KEYUP, code, 0);
    }
    else
    {
        PostMessageA(to, WM_KEYDOWN, code, 0);
        PostMessageA(to, WM_KEYUP, code, 0);
    }

    Sleep(500);
    return TRUE;
}

/* Until the button is down or up again: on a slow machine it takes a click late. */
static void waitForButton(HWND button, BOOL down)
{
    int tries;
    for (tries = 0; tries < 50 && !(SendMessageA(button, BM_GETSTATE, 0, 0) & BST_PUSHED) == down; ++tries)
    {
        Sleep(100);
    }
}

static BOOL doPress(struct Drive* drive, const char* with)
{
    HWND to = GetDlgItem(drive->window, atoi(with));
    const BOOL rests = !IsWindowEnabled(to);

    if (rests)
    {
        printf("press:%s rests\n", with);
    }

    SetForegroundWindow(drive->window);
    Sleep(500); /* as a real click does: a button behind another program's window takes none */
    PostMessageA(to, WM_LBUTTONDOWN, MK_LBUTTON, MAKELONG(8, 8));
    Sleep(200);

    if (!rests)
    {
        waitForButton(to, TRUE);
    }

    PostMessageA(to, WM_LBUTTONUP, 0, MAKELONG(8, 8));
    waitForButton(to, FALSE);
    Sleep(300);
    return TRUE;
}

static BOOL doShot(struct Drive* drive, const char* with)
{
    (void)drive;

    if (shot(with))
    {
        printf("no picture %s\n", with);
    }

    return TRUE;
}

static BOOL doMenu(struct Drive* drive, const char* with)
{
    PostMessageA(drive->window, WM_COMMAND, atoi(with), 0);
    return TRUE;
}

static BOOL doAsk(struct Drive* drive, const char* with)
{
    if (!SendMessageA(GetDlgItem(GetLastActivePopup(drive->window), 210), WM_SETTEXT, 0, (LPARAM)with))
    {
        puts("no question");
    }

    Sleep(500);
    return TRUE;
}

static BOOL doTray(struct Drive* drive, const char* with)
{
    PostMessageA(drive->window, WM_APP + 1, 1, atoi(with));
    Sleep(800);
    return TRUE;
}

/* write: and there:, which has no text */
static BOOL doWrite(struct Drive* drive, const char* with)
{
    char kind[64];
    const char* text = strchr(with, ',');
    const size_t length = text ? (size_t)(text - with) : strlen(with);
    HWND other;
    HWND edit;

    (void)drive;

    if (length >= sizeof kind)
    {
        return FALSE;
    }

    memcpy(kind, with, length);
    kind[length] = '\0';
    other = FindWindowA(kind, NULL);
    edit = other && text ? FindWindowExA(other, NULL, "Edit", NULL) : NULL;

    if (edit)
    {
        SendMessageA(edit, WM_SETTEXT, 0, (LPARAM)(text + 1));
        SendMessageA(edit, EM_SETMODIFY, TRUE, 0);
    }

    printf("%s %s\n", kind, other ? "runs" : "is gone");
    return TRUE;
}

static BOOL doText(struct Drive* drive, const char* with)
{
    const char* text = strchr(with, ',');

    SendMessageA(GetDlgItem(drive->window, atoi(with)), WM_SETTEXT, 0, (LPARAM)(text ? text + 1 : ""));
    Sleep(500);
    return TRUE;
}

static BOOL doPick(struct Drive* drive, const char* with)
{
    HWND to = GetDlgItem(drive->window, atoi(with));
    const char* row = strchr(with, ',');

    if (!row)
    {
        return FALSE;
    }

    SendMessageA(to, CB_SETCURSEL, atoi(row + 1), 0);
    SendMessageA(drive->window, WM_COMMAND, MAKEWPARAM(atoi(with), CBN_SELCHANGE), (LPARAM)to);
    Sleep(500);
    return TRUE;
}

static BOOL doYes(struct Drive* drive, const char* with)
{
    (void)with;
    PostMessageA(asked(drive->main), WM_COMMAND, IDOK, 0);
    Sleep(500);
    return TRUE;
}

static BOOL doNo(struct Drive* drive, const char* with)
{
    (void)with;
    PostMessageA(asked(drive->main), WM_COMMAND, IDCANCEL, 0);
    Sleep(500);
    return TRUE;
}

static BOOL doClose(struct Drive* drive, const char* with)
{
    (void)with;
    PostMessageA(drive->window, WM_CLOSE, 0, 0);
    return TRUE;
}

static BOOL doSays(struct Drive* drive, const char* with)
{
    char text[1024] = "";
    const HWND field = GetDlgItem(drive->window, atoi(with));

    SendMessageA(field, WM_GETTEXT, sizeof text, (LPARAM)text);
    printf("%s%s: %s\n", with, IsWindowEnabled(field) ? "" : " (rests)", text);
    return TRUE;
}

static BOOL doKill(struct Drive* drive, const char* with)
{
    const HWND window = FindWindowA(with, NULL);
    DWORD process = 0;
    HANDLE program;

    (void)drive;
    GetWindowThreadProcessId(window, &process);
    program = window ? OpenProcess(PROCESS_TERMINATE, FALSE, process) : NULL;
    printf("kill %s: %s\n", with, program && TerminateProcess(program, 9) ? "gone" : "not there");

    if (program)
    {
        CloseHandle(program);
    }

    return TRUE;
}

/* With a colon, more follows the name; without one it is the whole step. FALSE: not understood. */
static const struct
{
    const char* name;
    BOOL (*act)(struct Drive* drive, const char* with);
} kSteps[] =
{
    { "wait:", doWait },
    { "until:", doUntil },
    { "dialog", doDialog },
    { "window", doWindow },
    { "key:", doKey },
    { "press:", doPress },
    { "shot:", doShot },
    { "menu:", doMenu },
    { "ask:", doAsk },
    { "says:", doSays },
    { "tray:", doTray },
    { "write:", doWrite },
    { "there:", doWrite },
    { "kill:", doKill },
    { "text:", doText },
    { "pick:", doPick },
    { "yes", doYes },
    { "no", doNo },
    { "close", doClose }
};

static BOOL step(struct Drive* drive, const char* all)
{
    const char* colon = strchr(all, ':');
    size_t i;
    for (i = 0; i < sizeof kSteps / sizeof *kSteps; ++i)
    {
        const char* name = kSteps[i].name;
        const BOOL same = strchr(name, ':') ? !strncmp(all, name, strlen(name)) : !strcmp(all, name);
        if (same)
        {
            return kSteps[i].act(drive, colon ? colon + 1 : "");
        }
    }

    return FALSE;
}

int main(int argc, char** argv)
{
    struct Drive drive;
    const BOOL named = argc > 1 && !strncmp(argv[1], "class:", 6);
    int i;

    if (argc == 3 &&
        !strcmp(argv[1],
                "shell")) /* what Windows starts for a person: the Program Manager only listens to others as that */
    {
        return WritePrivateProfileStringA("boot", "shell", argv[2], "system.ini") ? 0 : 1;
    }

    drive.main = updraft(named ? argv[1] + 6 : "UpdraftWindow");
    drive.window = drive.main;

    if (!drive.window)
    {
        puts("no window");
        return 1;
    }

    for (i = named ? 2 : 1; i < argc; ++i)
    {
        if (!step(&drive, argv[i]))
        {
            printf("what is %s?\n", argv[i]);
        }
    }

    puts("driven");
    return 0;
}
