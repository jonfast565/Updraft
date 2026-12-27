/* DRIVE.EXE step...: a person at Windows 95, for the tests of the window. ID is a control's number in window/resource.h.
   wait:MS   press:ID (a button, with the mouse)   key:CODE,ID (a virtual key, as in 40 for down)   shot:FILE.BMP (the whole
   screen)   close   menu:ID (a menu command)   text:ID,TEXT (typed into a field)   pick:ID,N (in a list that opens)   yes (to the open question)   ask:TEXT (into the open question)   no (cancels it)   write:CLASS,TEXT (into another program's editor, not saved)   there:CLASS (whether that program runs)   dialog (from here on in the one that is open)   window (in the main one again)   tray:N (a left or right click on the icon: 0x202, 0x205 as 514, 517) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

static HWND updraft(void)
{
    int i;
    for (i = 0; i < 300; ++i)
    {
        HWND window = FindWindowA("UpdraftWindow", NULL);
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
        // with 256 colours, the numbers mean what the screen shows now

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

int main(int argc, char** argv)
{
    HWND main = updraft();
    HWND window = main;
    int i;
    int x;
    int y;

    if (!window)
    {
        puts("no window");
        return 1;
    }

    for (i = 1; i < argc; ++i)
    {
        const char* a = argv[i];
        const char* v = strchr(a, ':') ? strchr(a, ':') + 1 : "";
        if (!strncmp(a, "wait:", 5))
        {
            Sleep(atoi(v));
        }
        else if (!strcmp(a, "dialog"))
        {
            window = GetLastActivePopup(main);

            if (window == main)
            {
                puts("no dialog");
            }
        }
        else if (!strcmp(a, "window"))
        {
            window = main;
        }
        else if (!strncmp(a, "key:", 4) && sscanf(v, "%d,%d", &x, &y) == 2)
        {
            HWND to = GetDlgItem(window, y);
            PostMessageA(to, WM_KEYDOWN, x, 0);
            PostMessageA(to, WM_KEYUP, x, 0);
            Sleep(500);
        }
        else if (!strncmp(a, "press:", 6))
        {
            HWND to = GetDlgItem(window, atoi(v));

            if (!IsWindowEnabled(to))
            {
                printf("%s rests\n", a);
            }

            SetForegroundWindow(window);
            Sleep(500); /* as a real click does: a button behind another program's window takes none */
            PostMessageA(to, WM_LBUTTONDOWN, MK_LBUTTON, MAKELONG(8, 8));
            Sleep(200);
            PostMessageA(to, WM_LBUTTONUP, 0, MAKELONG(8, 8));
            Sleep(300);
        }
        else if (!strncmp(a, "shot:", 5))
        {
            if (shot(v))
            {
                printf("no picture %s\n", v);
            }
        }
        else if (!strncmp(a, "menu:", 5))
        {
            PostMessageA(window, WM_COMMAND, atoi(v), 0);
        }
        else if (!strncmp(a, "ask:", 4))
        {
            if (!SendMessageA(GetDlgItem(GetLastActivePopup(window), 210), WM_SETTEXT, 0, (LPARAM)v))
            {
                puts("no question");
            }

            Sleep(500);
        }
        else if (!strncmp(a, "tray:", 5))
        {
            PostMessageA(window, WM_APP + 1, 1, atoi(v));
            Sleep(800);
        }
        else if (!strncmp(a, "write:", 6) || !strncmp(a, "there:", 6))
        {
            char kind[64];
            const char* text = strchr(v, ',');
            HWND other;
            HWND edit;
            sprintf(kind, "%.*s", (int)(text ? text - v : (long)strlen(v)), v);
            other = FindWindowA(kind, NULL);
            edit = other && text ? FindWindowExA(other, NULL, "Edit", NULL) : NULL;

            if (edit)
            {
                SendMessageA(edit, WM_SETTEXT, 0, (LPARAM)(text + 1));
                SendMessageA(edit, EM_SETMODIFY, TRUE, 0);
            }

            printf("%s %s\n", kind, other ? "runs" : "is gone");
        }
        else if (!strncmp(a, "text:", 5))
        {
            SendMessageA(GetDlgItem(window, atoi(v)), WM_SETTEXT, 0,
                         (LPARAM)(strchr(v, ',') ? strchr(v, ',') + 1 : ""));
            Sleep(500);
        }
        else if (!strncmp(a, "pick:", 5))
        {
            SendMessageA(GetDlgItem(window, atoi(v)), CB_SETCURSEL, atoi(strchr(v, ',') + 1), 0);
            SendMessageA(window, WM_COMMAND, MAKEWPARAM(atoi(v), CBN_SELCHANGE), (LPARAM)GetDlgItem(window, atoi(v)));
            Sleep(500);
        }
        else if (!strcmp(a, "yes"))
        {
            PostMessageA(asked(main), WM_COMMAND, IDOK, 0);
            Sleep(500);
        }
        else if (!strcmp(a, "no"))
        {
            PostMessageA(asked(main), WM_COMMAND, IDCANCEL, 0);
            Sleep(500);
        }
        else if (!strcmp(a, "close"))
        {
            PostMessageA(window, WM_CLOSE, 0, 0);
        }
        else
        {
            printf("what is %s?\n", a);
        }
    }

    puts("driven");
    return 0;
}
