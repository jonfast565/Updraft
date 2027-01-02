#include "updraft/legacy/FarScreen.h"

#include "updraft/base/Json.h"
#include "updraft/desk/Wire.h"

#include <algorithm>
#include <utility>

namespace updraft::legacy
{

using base::Json;
using About = ScreenCall::About;

FarScreen::~FarScreen()
{
    drop();
}

void FarScreen::drop()
{
    if (m_helper)
    {
        m_helper.reset();
        m_ground.stop();
    }
}

bool FarScreen::there()
{
    if (m_helper || m_gone)
    {
        return m_helper.has_value();
    }

    const std::uint64_t now = milliseconds();

    if (m_triedAt != 0 && now - m_triedAt < kAgain)
    {
        return false;
    }

    m_triedAt = std::max<std::uint64_t>(now, 1);
    m_helper = m_ground.start();
    m_ended = false;
    m_banner = {};
    return m_helper.has_value();
}

std::optional<std::string> FarScreen::call(About about, std::string text)
{
    if (!m_helper)
    {
        return std::nullopt;
    }

    if (ScreenCall{ about, std::move(text) }.write(*m_helper->line))
    {
        if (auto answer = ScreenCall::read(*m_helper->line); answer && answer->about == about)
        {
            return std::move(answer->text);
        }
    }

    drop();
    m_gone = true;
    return std::nullopt;
}

std::string FarScreen::problem(bool control)
{
    if (!there())
    {
        return m_gone ? "view-unsupported" : "no-user";
    }

    const auto said = call(About::Problem, control ? "control" : "view");

    if (!said)
    {
        return "view-unsupported";
    }

    for (const char* known : { "", "locked", "no-user", "view-unsupported", "control-unsupported" })
    {
        if (*said != known)
        {
            continue;
        }

        // nobody will look, so nothing waits over there
        if (!*known || control)
        {
            return known;
        }

        drop();
        return known;
    }

    return "view-unsupported";
}

Screen::Answer FarScreen::ask(const Question& q)
{
    const auto said = there() ? call(About::Ask, Json()
                                                     .set("who", q.who)
                                                     .set("what", q.what)
                                                     .set("seconds", q.seconds)
                                                     .set("narrows", q.narrows)
                                                     .dump())
                              : std::nullopt;

    if (said && *said == "allowed")
    {
        return Answer::Allowed;
    }

    if (said && *said == "only-see")
    {
        return Answer::OnlySeeing;
    }

    drop();
    return !said || *said == "silent" ? Answer::Silent : Answer::Denied;
}

void FarScreen::show(const Banner& b)
{
    if (!there() || b == m_banner)
    {
        return;
    }

    m_banner = b;
    call(About::Show,
         Json().set("who", b.who).set("what", b.what).set("code", b.code).set("minutes", b.minutes).dump());
}

void FarScreen::hide()
{
    call(About::Hide);
    drop();
    m_gone = false;
    m_ended = false;
    m_triedAt = 0;
}

void FarScreen::idle(int milliseconds)
{
    if (!m_helper)
    {
        return m_ground.rest(milliseconds);
    }

    if (const auto said = call(About::Idle, std::to_string(milliseconds)))
    {
        m_ended = m_ended || *said == "ended";
    }
}

Screen::Shape FarScreen::shape()
{
    const auto said = there() ? call(About::Shape) : std::nullopt;
    const Json shape = said ? Json::parse(*said).value_or(Json()) : Json();
    const std::int64_t width = shape["width"].asInt();
    const std::int64_t height = shape["height"].asInt();

    m_shape = {};

    if (width > 0 && height > 0 && width <= kLargest && height <= kLargest)
    {
        m_shape.width = int(width);
        m_shape.height = int(height);
        m_shape.layout = Layout::Xrgb32;
    }

    return m_shape;
}

const std::uint8_t* FarScreen::rows(int from, int count, int* stride)
{
    *stride = m_shape.width * 4;
    if (!m_helper || from < 0 || count < 1 || count > kMostRows || from + count > m_shape.height ||
        std::size_t(*stride) * std::size_t(count) > m_helper->size)
    {
        return nullptr;
    }

    const auto said = call(About::Rows, std::to_string(from) + " " + std::to_string(count) + " " +
                                            std::to_string(m_shape.width) + " " + std::to_string(m_shape.height));

    return said && *said == "there" ? m_helper->memory : nullptr;
}

bool FarScreen::inject(const desk::InputEvent& event)
{
    const auto said = call(About::Input, desk::Wire::encode(event));

    return said && *said == "done";
}

} // namespace updraft::legacy
