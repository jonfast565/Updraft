#include "Questions.h"

#include "updraft/base/Text.h"
#include "updraft/legacy/Engine.h"
#include "updraft/model/HelpRequest.h"
#include "updraft/model/SoftwareOffer.h"
#include "updraft/stuffit/Charset.h"

#include <algorithm>

namespace updraft::legacy
{

Questions::Question Questions::end(const Running& running)
{
    const Program& program = *running.chosen();

    if (program.service)
    {
        return Question
        {
            "Restart a Service",
            "Restart " + program.name + "? What uses it stops for a moment.",
            "Restart",
            {},
            false
        };
    }

    if (running.forces())
    {
        return Question
        {
            "Force a Program to End",
            "Force " + program.name + " to end? What it has not saved is lost.",
            "End",
            {},
            false
        };
    }

    return Question
    {
        "End a Program",
        "End " + program.name + "? It may ask what to save first.",
        "End",
        {},
        false
    };
}

Questions::Question Questions::help(int subject)
{
    const HelpRequest::Subject& about = HelpRequest::subjects().at(std::size_t(subject));
    const bool other = std::string_view(about.code) == "other";
    return Question
    {
        "Ask for Help",
        std::string(about.text) +
            ". An administrator sees your note and this computer's ID; everyone here sees the answer. Note" +
            (other ? ":" : " (optional):"),
        "Ask",
        {},
        true,
        true,
        other
    };
}

Questions::Question Questions::package(Action action, const View::Package& package)
{
    if (action == Action::Remove)
    {
        return Question
        {
            "Remove",
            "Remove " + package.name + "? It is removed for everyone who uses this computer.",
            "Remove",
            {},
            false
        };
    }

    return Question
    {
        "Ask for Software",
        "Ask for " + package.name + ". An administrator sees this computer's ID and your note (optional):",
        "Ask",
        {},
        true,
        true
    };
}

std::optional<Questions::Question> Questions::product(Action action, const View::Software& software,
                                                      base::TimePoint now)
{
    if (action == Action::AtTime)
    {
        return Question
        {
            "Install Later",
            "Install " + software.name + " " + software.target + " at (year-month-day hour:minute):",
            "Save",
            Engine::when(now + std::chrono::hours(12)),
            true
        };
    }

    if (action == Action::Channel)
    {
        return Question
        {
            "Channel",
            "Get " + software.name + " from the channel:",
            "Change",
            software.channel,
            true
        };
    }

    if (action == Action::RollBack)
    {
        return Question
        {
            "Roll Back",
            "Go back from " + software.name + " " + software.installed + " to " + software.previous +
                "? " + software.installed + " is then skipped.",
            "Roll Back",
            {},
            false
        };
    }

    return std::nullopt;
}

std::string Questions::problem(Action action, const std::string& answer, base::TimePoint now, bool needed)
{
    std::string why;

    if (needed && base::Text::trimmed(answer).empty())
    {
        return "Say in a few words what it is about";
    }

    if (action == Action::AtTime && !Engine::laterTime(answer, now, &why))
    {
        return why;
    }

    if (action == Action::Ask || action == Action::Help)
    {
        return answer.size() <= Contents::kMaxNote &&
                       SoftwareOffer::validNote(Charset::toUtf8(answer, Charset::Name::Windows1252))
                   ? std::string()
                   : SoftwareOffer::text("note");
    }

    if (action != Action::Channel)
    {
        return {};
    }

    const auto plain = [](unsigned char c)
    {
        return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '-' || c == '_' ||
               c == '.';
    };

    return !answer.empty() && answer.size() <= 80 && std::all_of(answer.begin(), answer.end(), plain)
               ? std::string()
               : "Letters, digits, - _ and . only";
}

} // namespace updraft::legacy
