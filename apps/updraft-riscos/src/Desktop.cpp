#include "Desktop.h"

#include "RiscFile.h"
#include "RiscSystem.h"
#include "Window.h"
#include "updraft/legacy/RiscOsFileType.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <kernel.h>
#include <swis.h>
#include <unixlib/local.h>

namespace updraft::riscos
{

namespace
{

constexpr int kTaskWord = 0x4b534154; // "TASK"
constexpr int kIconBar = -2;
constexpr int kRedraw = 1; // what Wimp_Poll says
constexpr int kOpen = 2;
constexpr int kClose = 3;
constexpr int kClicked = 6;
constexpr int kKey = 8;
constexpr int kChosen = 9;
constexpr int kMessage = 17;
constexpr int kMessageAsked = 18;
constexpr int kQuit = 0; // what a message says
constexpr int kDataSave = 1;
constexpr int kDataSaveAck = 2;
constexpr int kDataLoad = 3;
constexpr int kDataLoadAck = 4;
constexpr int kDataOpen = 5;
constexpr int kClaimEntity = 15;
constexpr int kDataRequest = 16;
constexpr int kEllipsis = 0x8c;
constexpr int kApplication = 0x2000; // the type of an application's folder

} // namespace

std::string Desktop::startUnseen(const char* name)
{
    constexpr int kVersion = 380; // windows inside windows
    static const int messages[] = { kDataSave, kDataSaveAck, kDataLoad, kDataOpen, kClaimEntity, kDataRequest, 0 };
    const _kernel_oserror* error =
        _swix(Wimp_Initialise, _INR(0, 3) | _OUT(1), kVersion, kTaskWord, name, messages, &s_task);

    return error ? std::string(error->errmess) : std::string();
}

std::string Desktop::start()
{
    if (const std::string why = startUnseen(kName); !why.empty())
    {
        return why;
    }

    int icon[9] = { -1, 0, -16, 68, 68, 0x1700301a }; // on the right: a sprite in the middle that takes clicks

    std::strcpy(reinterpret_cast<char*>(&icon[6]), "!updraft");
    _swix(Wimp_CreateIcon, _INR(0, 1), 0, icon);
    return {};
}

void Desktop::stop()
{
    _swix(Wimp_CloseDown, _INR(0, 1), s_task, kTaskWord);
}

void Desktop::poll(int hundredths)
{
    alignas(8) int block[64];

    int reason = 0;
    const _kernel_oserror* error =
        _swix(Wimp_PollIdle, _INR(0, 2) | _OUT(0), 0, block, RiscSystem::ticks() + std::uint32_t(hundredths), &reason);

    __pthread_vfp_reclaim();

    if (error)
    {
        s_ends = true;
        return;
    }

    if (reason != 0 && onEvent)
    {
        onEvent(block, 32);
    }

    if (s_holds && isPersons(reason, block))
    {
        s_kept.push_back({ reason, {} });
        std::copy_n(block, s_kept.back().block.size(), s_kept.back().block.begin());
        return;
    }

    take(reason, block);
}

// A file that is dropped on a window counts, too.
bool Desktop::isPersons(int reason, const int* block)
{
    const bool message = reason == kMessage || reason == kMessageAsked;

    return reason == kClose || reason == kClicked || reason == kKey || reason == kChosen ||
           (message && (block[4] == kDataLoad || block[4] == kDataOpen));
}

void Desktop::hold(bool holds)
{
    s_holds = holds;

    while (!s_holds && !s_kept.empty())
    {
        Kept kept = s_kept.front();

        s_kept.pop_front();
        take(kept.reason, kept.block.data());
    }
}

void Desktop::rest()
{
    constexpr std::uint32_t kTurn = 5;
    if (RiscSystem::ticks() - s_rested < kTurn)
    {
        return;
    }

    poll(0);
    s_rested = RiscSystem::ticks();
}

Window* Desktop::find(int handle)
{
    const auto found = s_windows.find(handle);

    return found == s_windows.end() ? nullptr : found->second;
}

void Desktop::drop(int handle)
{
    s_windows.erase(handle);
}

Window* Desktop::only(Window* window)
{
    Window* before = s_only;

    s_only = window;
    return before;
}

void Desktop::take(int reason, int* block)
{
    Window* window = reason >= 1 && reason <= 3 ? find(block[0]) : nullptr;
    switch (reason)
    {
    case kRedraw:
        if (window)
        {
            window->redraw();
        }

        return;
    case kOpen:
        if (window)
        {
            window->reopen(block);
        }

        return;
    case kClose:
        if (window && (!s_only || window->within(s_only)))
        {
            window->closed();
        }

        return;
    case kClicked:
        return click(block);
    case kKey:
        return key(block);
    case kChosen:
        return chosen(block);
    case kMessage:
    case kMessageAsked:
        return message(block);
    default:
        return;
    }
}

void Desktop::click(const int* block)
{
    if (block[3] == kIconBar)
    {
        if (onIcon)
        {
            onIcon(block[2]);
        }

        return;
    }

    Window* window = find(block[3]);
    if (window && (!s_only || window->within(s_only)))
    {
        window->clickedAt(block[0], block[1], block[2], block[4]);
    }
}

void Desktop::key(const int* block)
{
    Window* window = find(block[0]);
    const bool took = window && (!s_only || window->within(s_only)) && window->keyed(block[6], block[1]);
    if (!took)
    {
        _swix(Wimp_ProcessKey, _IN(0), block[6]);
    }
}

void Desktop::menu(std::shared_ptr<Menu> menu, int x, int y)
{
    s_menu = std::move(menu);
    s_menuX = x;
    s_menuY = y;
    _swix(Wimp_CreateMenu, _INR(1, 3), s_menu->block(), x, y);
}

void Desktop::menuAtPointer(std::shared_ptr<Menu> made)
{
    int at[5] = {};

    _swix(Wimp_GetPointerInfo, _IN(1), at);
    menu(std::move(made), at[0] - 64, at[1]);
}

// Adjust keeps a menu open, as everywhere in the desktop.
void Desktop::chosen(const int* block)
{
    constexpr int kAdjust = 1;
    int at[5] = {};
    const std::shared_ptr<Menu> open = s_menu; // it may make another

    _swix(Wimp_GetPointerInfo, _IN(1), at);

    if (!open)
    {
        return;
    }

    open->choose(block);

    if (at[2] & kAdjust && s_menu == open && !s_ends)
    {
        _swix(Wimp_CreateMenu, _INR(1, 3), open->block(), s_menuX, s_menuY);
    }
}

int Desktop::size(const int* block)
{
    return block[0] < 256 ? block[0] : 256;
}

void Desktop::message(int* block)
{
    if (block[4] == kQuit)
    {
        s_ends = true;
        return;
    }

    if (block[1] == s_task)
    {
        return; // our own, to everybody
    }

    if (block[4] == kClaimEntity)
    {
        s_owns = s_owns && !(block[5] & 4);
        return;
    }

    if (block[4] == kDataRequest)
    {
        return giveCopy(block);
    }

    if (block[4] == kDataSaveAck)
    {
        return writeCopy(block);
    }

    const std::string name(reinterpret_cast<const char*>(&block[11]),
                           strnlen(reinterpret_cast<const char*>(&block[11]), std::size_t(size(block) - 44)));

    if (block[4] == kDataOpen && block[10] == kApplication && onAgain && name == RiscFile::real("<Updraft$Dir>"))
    {
        onAgain();
        block[3] = block[2];
        block[4] = kDataLoadAck;
        _swix(Wimp_SendMessage, _INR(0, 2), kMessage, block, block[1]);
        return;
    }

    Window* window = block[4] == kDataLoad ? find(block[5]) : nullptr;

    if (!window || (s_only && !window->within(s_only)))
    {
        return;
    }

    const int sender = block[1];

    block[3] = block[2];
    block[4] = kDataLoadAck;
    _swix(Wimp_SendMessage, _INR(0, 2), kMessage, block, sender);
    window->top()->dropped(name);
}

void Desktop::copy(const std::string& text)
{
    constexpr int kClipboard = 4;
    int block[6] = { sizeof block, 0, 0, 0, kClaimEntity, kClipboard };

    s_copied = text;
    s_owns = !_swix(Wimp_SendMessage, _INR(0, 2), kMessage, block, 0);
}

// Another task pastes: it is told what there is, and says where it wants the file.
void Desktop::giveCopy(int* block)
{
    if (!s_owns || !(block[9] & 4))
    {
        return;
    }

    const int sender = block[1];
    int out[16] = {};

    out[0] = sizeof out;
    out[3] = block[2];
    out[4] = kDataSave;

    std::memcpy(&out[5], &block[5], 4 * sizeof(int)); // the window, the icon and the place there
    out[9] = int(s_copied.size());
    out[10] = legacy::RiscOsFileType::kText;
    std::strcpy(reinterpret_cast<char*>(&out[11]), "Text");
    _swix(Wimp_SendMessage, _INR(0, 2), kMessage, out, sender);
}

void Desktop::writeCopy(int* block)
{
    const char* path = reinterpret_cast<const char*>(&block[11]);

    if (!s_owns || strnlen(path, 200) == 200)
    {
        return;
    }

    std::FILE* out = std::fopen(path, "wb");

    if (!out)
    {
        return;
    }

    const bool all = std::fwrite(s_copied.data(), 1, s_copied.size(), out) == s_copied.size();
    if (std::fclose(out) != 0 || !all)
    {
        return;
    }

    const int sender = block[1];

    RiscFile::setType(path, legacy::RiscOsFileType::kText);
    block[3] = block[2];
    block[4] = kDataLoad;
    _swix(Wimp_SendMessage, _INR(0, 2), kMessage + 1, block, sender);
}

int Desktop::width(const std::string& text)
{
    int out = 0;

    if (_swix(Wimp_TextOp, _INR(0, 2) | _OUT(0), 1, text.c_str(), 0, &out))
    {
        return int(text.size()) * 16;
    }

    return out;
}

std::string Desktop::cut(const std::string& text, int wide)
{
    if (width(text) <= wide)
    {
        return text;
    }

    std::size_t fits = 0;

    std::size_t tooLong = text.size();
    while (tooLong - fits > 1)
    {
        const std::size_t half = (fits + tooLong) / 2;

        (width(text.substr(0, half) + char(kEllipsis)) <= wide ? fits : tooLong) = half;
    }

    return text.substr(0, fits) + char(kEllipsis);
}

void Desktop::say(const std::string& text)
{
    _kernel_oserror box = {};
    constexpr int kOkOnly = 1 | 1 << 8 | 1 << 9; // OK; not an error, but information

    std::strncpy(box.errmess, text.c_str(), sizeof box.errmess - 1);
    _swix(Wimp_ReportError, _INR(0, 5), &box, kOkOnly, kName, "!updraft", 1, 0);
}

void Desktop::busy(bool busy)
{
    s_busy += busy ? 1 : -1;
    _swix(busy ? Hourglass_On : Hourglass_Off, 0);
}

} // namespace updraft::riscos
