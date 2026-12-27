// +--------------------------------------------------------------------------------------------------+
// | File:        Port.h                                                                              |
// | Description: Leaves the port as it was.                                                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <Events.h>
#include <Windows.h>
#include <cstdio>
#include <Files.h>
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

// Leaves the port as it was.
class Port
{
public:
    explicit Port(WindowPtr window);

    ~Port()
    {
        PenNormal();
        TextFont(m_font);
        TextSize(m_size);
        TextMode(m_mode);
        SetPort(m_before);
    }

    Port(const Port&) = delete;
    Port& operator=(const Port&) = delete;

private:
    GrafPtr m_before = nullptr;
    short m_font;
    short m_size;
    short m_mode;
};

} // namespace updraft::macos9
