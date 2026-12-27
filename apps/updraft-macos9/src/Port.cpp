#include "Port.h"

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

Port::Port(WindowPtr window)
{
    GetPort(&m_before);
    SetPort(window);
    m_font = window->txFont;
    m_size = window->txSize;
    m_mode = window->txMode;
    PenNormal();
}

} // namespace updraft::macos9
