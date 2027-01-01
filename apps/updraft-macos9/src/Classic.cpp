#include "Classic.h"

#include "MacFile.h"
#include "MacSystem.h"
#include "Mixed.h"
#include "Port.h"
#include "TabInfo.h"

#include <algorithm>
#include <cstring>
#include <Dialogs.h>
#include <Memory.h>
#include <OSUtils.h>
#include <Quickdraw.h>
#include <Resources.h>
#include <TextEdit.h>
#include <TextUtils.h>
#include <ToolUtils.h>

namespace updraft::macos9
{

using namespace platinum;

namespace
{

constexpr short kGeneva = 3;
constexpr short kChicago = 0;
constexpr short kTabHeight = 22;
constexpr short kTabGap = 24;
constexpr short kSystemCheckBox = 1;
constexpr short kScrollBar = 16;
constexpr short kThumb = 129;
constexpr short kDisabled = 255;

enum : short
{
    kDraw = 0,
    kTest = 1,
    kRegions = 2,
    kRegion = 10,
    kThumbRegion = 11
}; // what a control's own code is asked

void draw(const std::string& text)
{
    Str255 otherText;

    MacFile::pstring(text, otherText);
    DrawString(otherText);
}

}

short Classic::width(const std::string& text)
{
    Str255 otherText;

    MacFile::pstring(text, otherText);
    return StringWidth(otherText);
}

Classic::Part* Classic::find(ControlHandle control)
{
    auto hasControl = [control](const Part& p)
    {
        return p.control == control;
    };

    const auto found = std::find_if(s_parts.begin(), s_parts.end(), std::move(hasControl));

    return found == s_parts.end() ? nullptr : &*found;
}

bool Classic::visible(const Part& part)
{
    const Part* in = part.inside ? find(part.inside) : nullptr;

    return part.shown && (!in || visible(*in));
}

void Classic::apply(const Part& part)
{
    const bool show = visible(part);
    if (show != bool((**part.control).contrlVis))
    {
        (**part.control).contrlVis = show ? 255 : 0; // the window is drawn again afterwards
    }

    const auto window = [](const Part& p)
    {
        return (**p.control).contrlOwner;
    };

    const bool main = window(part) == window(s_parts.front()); // the only one that is told when it goes to the back
    const short look = part.enabled && (s_active || !main) ? 0 : kDisabled;
    if ((**part.control).contrlHilite != look)
    {
        HiliteControl(part.control, look);
    }
}

// The resource is one jump; where to is known only now.
void Classic::leadToDefine()
{
    static bool done = false;

    if (done)
    {
        return;
    }

    done = true;

    constexpr unsigned long kKind = kPascalStackBased | 3ul << 4 | 2ul << 6 | 3ul << 8 | 2ul << 10 | 3ul << 12;
    const Handle code = GetResource('CDEF', 128);

    if (!code)
    {
        return;
    }

    HNoPurge(code);
    HLock(code);

    const UniversalProcPtr to = Mixed::routine(&Classic::define, kKind);

    std::memcpy(*code + 2, &to, sizeof to);

#ifdef __m68k__
    if (MacSystem::codeCache())
    {
        FlushCodeCache(); // PowerPC interprets it
    }
#endif
}

ControlHandle Classic::make(WindowPtr window, const Rect& place, const unsigned char* title, short value, short most,
                            short kind, long reference)
{
    leadToDefine();

    const short own = kind == kLargeTabs        ? kOwnKind
                      : kind == kTitledGroupBox ? kOwnKind + 1
                      : kind == kStaticText     ? kOwnKind + 2
                                                : kOwnKind + 3;
    const short system = kind == kPushButton      ? 0
                         : kind == kCheckBox      ? kSystemCheckBox
                         : kind == kLiveScrollBar ? kScrollBar
                                                  : own;
    Rect rect = place;
    const ControlHandle handle = NewControl(window, &rect, title, true, value, 0, most, system, reference);
    Part part;
    part.control = handle;
    part.kind = kind;

    s_parts.push_back(part);
    return handle;
}

long Classic::answer(short variant, ControlHandle control, short message, long parameter)
{
    const Part* part = find(control);

    if (message == kDraw && part && (**control).contrlVis)
    {
        draw(*part, variant);
    }

    if (message == kTest && part && variant == 0 && (**control).contrlVis)
    {
        Point at;

        std::memcpy(&at, &parameter, sizeof at);
        return tabAt(*part, at);
    }

    if (message == kRegions || message == kRegion || message == kThumbRegion)
    {
        const Rect rect = (**control).contrlRect;

        RectRgn(reinterpret_cast<RgnHandle>(message == kRegions ? parameter & 0x7fffffff : parameter), &rect);
    }

    return 0;
}

void Classic::draw(const Part& part, short kind)
{
    const Port port((**part.control).contrlOwner);
    Rect rect = (**part.control).contrlRect;

    if (kind == 0)
    {
        return drawTabs(part, rect);
    }

    if (kind == 2)
    {
        return drawText(part.text, rect, part.small);
    }

    if (kind == 1)
    {
        const std::string title = MacFile::text((**part.control).contrlTitle);

        TextFont(kChicago);
        TextSize(12);

        Rect frame = rect;
        Rect gap = rect;
        frame.top = short(rect.top + 8);

        FrameRect(&frame);
        gap.left = short(rect.left + 8);
        gap.right = short(gap.left + width(title) + 8);
        gap.bottom = short(rect.top + 16);

        if (title.empty())
        {
            return;
        }

        EraseRect(&gap);
        MoveTo(short(gap.left + 4), short(rect.top + 12));
        return macos9::draw(title);
    }

    const int all = rect.right - rect.left - 2, most = std::max<int>(1, (**part.control).contrlMax);

    EraseRect(&rect);
    FrameRect(&rect);
    InsetRect(&rect, 1, 1);

    if (part.unknown)
    {
        // a block that wanders
        rect.left = short(rect.left + all * (s_phase % 8) / 8);
        rect.right = short(rect.left + all / 8);
    }
    else
    {
        rect.right = short(rect.left + long(all) * (**part.control).contrlValue / most);
    }

    if (rect.right > rect.left)
    {
        PaintRect(&rect);
    }
}

short Classic::tabAt(const Part& part, Point at)
{
    const Port port((**part.control).contrlOwner);
    const Rect rect = (**part.control).contrlRect;

    TextFont(kChicago);
    TextSize(12);

    int left = rect.left + 8;
    for (std::size_t i = 0; i < part.tabs.size(); ++i)
    {
        const int right = left + width(part.tabs[i]) + kTabGap;

        if (at.v >= rect.top && at.v < rect.top + kTabHeight && at.h >= left && at.h < right)
        {
            return short(i + 1);
        }

        left = right;
    }

    return 0;
}

void Classic::drawTabs(const Part& part, const Rect& all)
{
    Rect body = all;
    body.top = short(all.top + kTabHeight - 1);

    TextFont(kChicago);
    TextSize(12);
    FrameRect(&body);

    int left = all.left + 8;
    for (std::size_t i = 0; i < part.tabs.size(); ++i)
    {
        const int right = left + width(part.tabs[i]) + kTabGap;
        const bool chosen = int(i) + 1 == (**part.control).contrlValue;
        Rect tab = { short(all.top + (chosen ? 0 : 3)), short(left), short(all.top + kTabHeight), short(right + 1) };

        EraseRect(&tab);
        FrameRect(&tab);

        if (chosen)
        {
            // open to what is below
            PenMode(patBic);
            MoveTo(short(left + 1), short(tab.bottom - 1));
            LineTo(short(right - 1), short(tab.bottom - 1));
            PenNormal();
        }

        MoveTo(short(left + kTabGap / 2), short(all.top + 16));
        macos9::draw(part.tabs[i]);
        left = right;
    }
}

void Classic::drawText(const std::string& text, const Rect& in, bool small)
{
    Rect rect = in;

    TextFont(small ? kGeneva : kChicago);
    TextSize(small ? 9 : 12);
    TETextBox(const_cast<char*>(text.data()), long(text.size()), &rect, 0);
}

// Around the button that Return presses.
void Classic::drawRing(const Part& part)
{
    const Port port((**part.control).contrlOwner);
    Rect rect = (**part.control).contrlRect;

    InsetRect(&rect, -4, -4);
    PenSize(3, 3);
    FrameRoundRect(&rect, 16, 16);
}

long Classic::RegisterAppearanceClient()
{
    return noErr;
}

long Classic::SetThemeWindowBackground(WindowPtr, short, Boolean)
{
    return noErr;
} // white

OSErr Classic::CreateRootControl(WindowPtr, ControlHandle* root)
{
    *root = nullptr;

    return noErr;
}

OSErr Classic::GetDialogItemAsControl(DialogPtr dialog, short item, ControlHandle* control)
{
    short kind = 0;
    Rect rect;
    Handle handle = nullptr;

    GetDialogItem(dialog, item, &kind, &handle, &rect);

    *control = ControlHandle(handle);

    return noErr;
}

long Classic::DrawThemeListBoxFrame(const Rect* box, unsigned long)
{
    Rect rect = *box;

    PenNormal();
    InsetRect(&rect, -1, -1);
    FrameRect(&rect);
    return noErr;
}

long Classic::DrawThemeButton(const Rect* box, unsigned short kind, const ButtonLook* look, const ButtonLook*,
                              UniversalProcPtr, UniversalProcPtr, unsigned long)
{
    if (kind == kPopUpButton)
    {
        return drawPopUp(*box, look->state == kActive), noErr;
    }

    Rect rect = *box;

    EraseRect(&rect);
    MoveTo(rect.left, short(rect.bottom - 1));
    LineTo(short(rect.right - 1), short(rect.bottom - 1));
    LineTo(short(rect.right - 1), rect.top);
    return noErr;
}

// A box with a shadow and a triangle, as System 7 has them; one that rests has no triangle.
void Classic::drawPopUp(const Rect& box, bool can)
{
    Rect rect = box;

    --rect.right;
    --rect.bottom;
    PenNormal();
    EraseRect(&rect);
    FrameRect(&rect);
    MoveTo(short(rect.left + 3), rect.bottom);
    LineTo(rect.right, rect.bottom);
    LineTo(rect.right, short(rect.top + 3));

    for (short i = 0; can && i < 6; ++i)
    {
        MoveTo(short(rect.right - 20 + i), short(rect.top + 7 + i));
        LineTo(short(rect.right - 10 - i), short(rect.top + 7 + i));
    }
}

long Classic::UseThemeFont(unsigned short, short)
{
    TextFont(kGeneva);
    TextSize(9);
    return noErr;
}

OSErr Classic::EmbedControl(ControlHandle control, ControlHandle inside)
{
    if (Part* part = find(control))
    {
        part->inside = inside;
        apply(*part);
    }

    return noErr;
}

OSErr Classic::ActivateControl(ControlHandle control)
{
    if (Part* part = find(control))
    {
        part->enabled = true;
        apply(*part);
        return noErr;
    }

    s_active = true; // no control: the whole window

    for (const Part& p : s_parts)
    {
        apply(p);
    }

    return noErr;
}

OSErr Classic::DeactivateControl(ControlHandle control)
{
    if (Part* part = find(control))
    {
        part->enabled = false;
        apply(*part);
        return noErr;
    }

    s_active = false;

    for (const Part& p : s_parts)
    {
        apply(p);
    }

    return noErr;
}

OSErr Classic::SetControlVisibility(ControlHandle control, Boolean shown, Boolean)
{
    if (Part* part = find(control))
    {
        part->shown = shown;
    }

    for (const Part& p : s_parts)
    {
        apply(p);
    }

    return noErr;
}

OSErr Classic::SetControlFontStyle(ControlHandle control, const FontStyle*)
{
    if (Part* part = find(control))
    {
        part->small = true;
    }

    return noErr;
}

OSErr Classic::SetControlData(ControlHandle control, short part, OSType what, long size, const void* data)
{
    Part* found = find(control);

    if (!found)
    {
        return noErr;
    }

    if (what == kTextTag)
    {
        found->text.assign(static_cast<const char*>(data), std::size_t(size));
    }

    if (what == kDefaultTag)
    {
        found->ring = *static_cast<const Boolean*>(data);
    }

    if (what == kIndeterminateTag)
    {
        found->unknown = *static_cast<const Boolean*>(data);
    }

    if (what == kTabTag)
    {
        found->tabs.resize(std::max<std::size_t>(found->tabs.size(), std::size_t(part)));
        found->tabs[std::size_t(part - 1)] = MacFile::text(static_cast<const TabInfo*>(data)->name);
    }

    return noErr;
}

ControlHandle Classic::FindControlUnderMouse(Point where, WindowPtr window, short* part)
{
    ControlHandle found = nullptr;
    *part = FindControl(where, window, &found);

    return found;
}

short Classic::HandleControlClick(ControlHandle control, Point where, short, ControlActionUPP action)
{
    const Part* found = find(control);

    if (found && found->kind == kLargeTabs)
    {
        const short tab = tabAt(*found, where);

        if (tab)
        {
            SetControlValue(control, tab);
        }

        return tab;
    }

    ControlHandle at = nullptr;
    const bool thumb =
        found && found->kind == kLiveScrollBar && FindControl(where, (**control).contrlOwner, &at) == kThumb;
    const short part = TrackControl(control, where, thumb ? nullptr : action);

    if (!thumb || !part || !action)
    {
        return part;
    }

#ifdef __m68k__ // the older scroll bar says it only at the end
    action(control, kThumb);
#else
    constexpr unsigned long kKind = kPascalStackBased | 3ul << 6 | 2ul << 8;

    CallUniversalProc(UniversalProcPtr(action), kKind, control, kThumb);
#endif
    return part;
}

OSErr Classic::IdleControls(WindowPtr)
{
    static unsigned long next = 0;

    if (TickCount() < next)
    {
        return noErr;
    }

    next = TickCount() + 10;
    ++s_phase;

    for (const Part& p : s_parts)
    {
        if (p.kind == kProgressBar && p.unknown && (**p.control).contrlVis)
        {
            draw(p, 3);
        }
    }

    return noErr;
}

void Classic::forget(WindowPtr window)
{
    auto matches = [window](const Part& p)
    {
        return (**p.control).contrlOwner == window;
    };

    std::erase_if(s_parts, std::move(matches));
}

void Classic::drawOver()
{
    for (const Part& p : s_parts)
    {
        if (p.ring && (**p.control).contrlVis)
        {
            drawRing(p);
        }
    }
}

namespace
{

short s_onReturn = 1;
short s_onEscape = 1;
UniversalProcPtr s_asked = nullptr; // the caller's own filter

Boolean callersKeys(DialogPtr dialog, EventRecord* e, short* item)
{
    if (!s_asked)
    {
        return false;
    }

#ifdef __m68k__
    return reinterpret_cast<ModalFilterProcPtr>(s_asked)(dialog, e, item);
#else
    return Boolean(CallUniversalProc(s_asked, uppModalFilterProcInfo, dialog, e, item));
#endif
}

pascal Boolean alertKeys(DialogPtr dialog, EventRecord* e, short* item)
{
    if (e->what != keyDown && e->what != autoKey)
    {
        return callersKeys(dialog, e, item);
    }

    const char c = char(e->message & charCodeMask);
    const bool enter = c == 0x0d || c == 0x03;

    if (!enter && c != 0x1b)
    {
        return false;
    }

    *item = enter ? s_onReturn : s_onEscape;

    return true;
}

}

short Classic::height(const unsigned char* text, const Rect& at)
{
    Rect rect = at;
    const TEHandle lines = TENew(&rect, &rect);

    if (!lines)
    {
        return short(at.bottom - at.top);
    }

    TESetText(reinterpret_cast<char*>(const_cast<unsigned char*>(text)) + 1, text[0], lines);
    TECalText(lines);

    const short high = short(text[0] == 0 ? 0 : (**lines).nLines * (**lines).lineHeight);

    TEDispose(lines);
    return high;
}

// The dialog is as high as its two texts need.
void Classic::fit(DialogPtr dialog, const unsigned char* title, const unsigned char* text)
{
    enum : short
    {
        kYes = 1,
        kNo = 2,
        kTitle = 3,
        kText = 4,
        kIcon = 5,
        kOther = 6
    };

    const Port port(dialog);

    const auto at = [dialog](short number)
    {
        short what;
        Handle none;
        Rect rect;

        GetDialogItem(dialog, number, &what, &none, &rect);
        return rect;
    };

    const auto place = [dialog](short number, const Rect& to)
    {
        short what;
        Handle thing;
        Rect rect;

        GetDialogItem(dialog, number, &what, &thing, &rect);
        SetDialogItem(dialog, number, what, thing, &to);
    };

    Rect head = at(kTitle);
    Rect body = at(kText);
    head.bottom = short(head.top + height(title, head));

    place(kTitle, head);

    const short high = height(text, body);

    body.top = short(head.bottom + 6);
    body.bottom = short(body.top + high);
    place(kText, body);

    const Rect yes = at(kYes);
    const short up = short(yes.top - (std::max(body.bottom, at(kIcon).bottom) + 12));

    for (const short number : { kYes, kNo, kOther })
    {
        Rect rect = at(number);

        OffsetRect(&rect, 0, short(-up));
        place(number, rect);

        ControlHandle handle = nullptr;
        if (GetDialogItemAsControl(dialog, number, &handle) == noErr && handle)
        {
            MoveControl(handle, rect.left, rect.top);
        }
    }

    SizeWindow(dialog, dialog->portRect.right, short(dialog->portRect.bottom - up), true);
}

void Classic::drawWithRing(DialogPtr dialog, short button)
{
    const Port port(dialog);

    DrawDialog(dialog);

    short what = 0;
    Handle none = nullptr;
    Rect ring;

    GetDialogItem(dialog, button, &what, &none, &ring);
    InsetRect(&ring, -4, -4);
    PenSize(3, 3);
    FrameRoundRect(&ring, 16, 16);
}

OSErr Classic::StandardAlert(short kind, const unsigned char* error, const unsigned char* explanation,
                             const void* options, short* hit)
{
    enum : short
    {
        kYes = 1,
        kNo = 2,
        kTitle = 3,
        kText = 4,
        kIcon = 5,
        kOther = 6
    };

    constexpr short kThird = 3; // what the Appearance Manager calls the other button
    const auto* buttons = static_cast<const AlertButtons*>(options);
    const DialogPtr dialog = GetNewDialog(130, nullptr, WindowPtr(-1));

    if (!dialog)
    {
        return memFullErr;
    }

    const auto item = [dialog](short number)
    {
        ControlHandle handle;

        GetDialogItemAsControl(dialog, number, &handle);
        return handle;
    };

    SetDialogItemText(Handle(item(kTitle)), error);
    SetDialogItemText(Handle(item(kText)), explanation);

    if (buttons)
    {
        SetControlTitle(item(kYes), buttons->yes);
    }

    if (buttons && buttons->no)
    {
        SetControlTitle(item(kNo), buttons->no);
    }
    else
    {
        HideDialogItem(dialog, kNo);
    }

    if (buttons && buttons->other)
    {
        SetControlTitle(item(kOther), buttons->other);
    }
    else
    {
        HideDialogItem(dialog, kOther);
    }

    short what = 0;
    Rect rect;
    Handle none = nullptr;

    GetDialogItem(dialog, kIcon, &what, &none, &rect);

    if (const Handle icon = GetIcon(kind))
    {
        SetDialogItem(dialog, kIcon, what, icon, &rect);
    }

    fit(dialog, error, explanation);
    s_asked = buttons ? buttons->filter : nullptr;
    s_onReturn = buttons ? buttons->standard : short(kYes);
    s_onEscape = buttons && buttons->no ? short(kNo) : short(kYes);

    static const ModalFilterUPP keys = NewModalFilterUPP(&alertKeys);

    ShowWindow(dialog);
    drawWithRing(dialog, s_onReturn);

    do
    {
        ModalDialog(keys, hit);
    } while (*hit != kYes && *hit != kNo && *hit != kOther);

    *hit = *hit == kOther ? kThird : *hit;

    DisposeDialog(dialog);
    return noErr;
}

} // namespace updraft::macos9
