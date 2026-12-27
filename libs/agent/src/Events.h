// +--------------------------------------------------------------------------------------------------+
// | File:        Events.h                                                                            |
// | Description: Reads events out of one query.                                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "EventHandle.h"
#include "updraft/manage/LogLine.h"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <winevt.h>
#include <winsvc.h>
#include <algorithm>
#include <map>
#include <optional>
#include <set>
#include <utility>
#include <vector>
#endif

namespace updraft::agent
{

#ifdef _WIN32
// Reads events out of one query. A publisher's texts are opened once each.
class Events
{
public:
    struct One
    {
        manage::LogLine line;
        std::uint64_t record = 0;
        std::string channel;
    };

    std::optional<One> read(EVT_HANDLE event);

private:
    static std::wstring text(const EVT_VARIANT& v)
    {
        return v.Type == EvtVarTypeString && v.StringVal ? v.StringVal : L"";
    }

    std::string message(const std::wstring& provider, EVT_HANDLE event);

    EventHandle m_system{ EvtCreateRenderContext(0, nullptr, EvtRenderContextSystem) };
    std::map<std::wstring, EventHandle> m_texts;
};

#endif

} // namespace updraft::agent
