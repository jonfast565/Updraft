#include "Events.h"

#include "EventHandle.h"
#include "updraft/manage/LogLevel.h"
#ifdef _WIN32
#include "updraft/base/Text.h"
#endif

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
std::optional<Events::One> Events::read(EVT_HANDLE event)
{
    std::vector<char> room(64 * 1024);

    DWORD size = 0;
    DWORD count = 0;
    if (!EvtRender(m_system.get(), event, EvtRenderEventValues, DWORD(room.size()), room.data(), &size, &count) ||
        count <= EvtSystemChannel)
    {
        return std::nullopt;
    }

    const auto* v = reinterpret_cast<const EVT_VARIANT*>(room.data());
    One one;
    const std::wstring provider = text(v[EvtSystemProviderName]);
    one.line.source = base::Text::fromWide(provider.c_str());
    one.line.ms = std::int64_t(v[EvtSystemTimeCreated].FileTimeVal / 10000) - 11644473600000LL;
    const int level = v[EvtSystemLevel].Type == EvtVarTypeByte ? v[EvtSystemLevel].ByteVal : 4;
    one.line.level = level == 1 || level == 2 ? manage::LogLevel::Error
                     : level == 3             ? manage::LogLevel::Warning
                     : level == 5             ? manage::LogLevel::Debug
                                              : manage::LogLevel::Info;
    one.record = v[EvtSystemEventRecordId].UInt64Val;
    one.channel = base::Text::fromWide(text(v[EvtSystemChannel]).c_str());
    const unsigned id = v[EvtSystemEventID].Type == EvtVarTypeUInt16 ? v[EvtSystemEventID].UInt16Val : 0;
    one.line.text = std::to_string(id) + ": " + message(provider, event);

    return one;
}

std::string Events::message(const std::wstring& provider, EVT_HANDLE event)
{
    auto it = m_texts.find(provider);

    if (it == m_texts.end())
    {
        it = m_texts.emplace(provider, EventHandle(EvtOpenPublisherMetadata(nullptr, provider.c_str(), nullptr, 0, 0)))
                 .first;
    }

    std::vector<wchar_t> room(16 * 1024);
    DWORD used = 0;
    if (it->second && EvtFormatMessage(it->second.get(), event, 0, 0, nullptr, EvtFormatMessageEvent,
                                       DWORD(room.size()), room.data(), &used))
    {
        return base::Text::fromWide(room.data());
    }

    return "(its program's texts are missing)";
}

#endif

} // namespace updraft::agent
