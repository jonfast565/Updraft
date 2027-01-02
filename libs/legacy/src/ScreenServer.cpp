#include "updraft/legacy/ScreenServer.h"

#include "updraft/base/Json.h"
#include "updraft/base/Text.h"
#include "updraft/desk/Wire.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>

namespace updraft::legacy
{

using base::Json;
using About = ScreenCall::About;

void ScreenServer::run()
{
    while (const auto call = ScreenCall::read(m_line))
    {
        const auto said = answer(*call);
        if (!said || !ScreenCall{ call->about, *said }.write(m_line))
        {
            break;
        }
    }

    m_screen.hide();
}

std::optional<std::string> ScreenServer::answer(const ScreenCall& call)
{
    switch (call.about)
    {
    case About::Problem:
        return m_screen.problem(call.text == "control");
    case About::Ask:
        return ask(call.text);
    case About::Show:
        return show(call.text);
    case About::Hide:
        m_screen.hide();
        return "";
    case About::Idle:
        return idle(call.text);
    case About::Shape:
        return shape();
    case About::Rows:
        return rows(call.text);
    case About::Input:
        return input(call.text);
    }

    return std::nullopt;
}

std::string ScreenServer::ask(const std::string& text)
{
    const Json q = Json::parse(text).value_or(Json());
    switch (
        m_screen.ask({ q["who"].asString(), q["what"].asString(), int(q["seconds"].asInt()), q["narrows"].asBool() }))
    {
    case Screen::Answer::Allowed:
        return "allowed";
    case Screen::Answer::OnlySeeing:
        return "only-see";
    case Screen::Answer::Silent:
        return "silent";
    case Screen::Answer::Denied:
        break;
    }

    return "denied";
}

std::string ScreenServer::show(const std::string& text)
{
    const Json b = Json::parse(text).value_or(Json());

    m_screen.show({ b["who"].asString(), b["what"].asString(), b["code"].asString(), int(b["minutes"].asInt()) });
    return "";
}

std::string ScreenServer::idle(const std::string& text)
{
    m_screen.idle(std::clamp(std::atoi(text.c_str()), 0, kLongestIdle));
    return m_screen.ended() ? "ended" : "";
}

std::string ScreenServer::shape()
{
    const Screen::Shape now = m_screen.shape();

    return now.layout == Screen::Layout::Xrgb32 ? Json().set("width", now.width).set("height", now.height).dump()
                                                : "{}";
}

std::string ScreenServer::rows(const std::string& text)
{
    const auto parts = base::Text::split(text, ' ');

    if (parts.size() != 4)
    {
        return "";
    }

    const int from = std::atoi(parts[0].c_str());
    const int count = std::atoi(parts[1].c_str());
    const std::size_t width = std::size_t(std::max(0, std::atoi(parts[2].c_str())));
    const int height = std::atoi(parts[3].c_str());
    const Screen::Shape now = m_screen.shape();

    // another size since it was asked for: the client asks again
    if (from < 0 || count < 1 || count > Screen::kMostRows || std::size_t(now.width) != width || now.height != height ||
        from + count > height || width * 4 * std::size_t(count) > m_size)
    {
        return "";
    }

    int stride = 0;
    const std::uint8_t* rows = m_screen.rows(from, count, &stride);

    for (int y = 0; rows && y < count; ++y)
    {
        std::memcpy(m_memory + std::size_t(y) * width * 4, rows + std::ptrdiff_t(y) * stride, width * 4);
    }

    return rows ? "there" : "";
}

std::string ScreenServer::input(const std::string& text)
{
    const auto message = desk::Wire::decode(text);
    const auto* event = message ? std::get_if<desk::InputEvent>(&*message) : nullptr;

    return event && m_screen.inject(*event) ? "done" : "";
}

} // namespace updraft::legacy
