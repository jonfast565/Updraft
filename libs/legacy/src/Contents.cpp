#include "updraft/legacy/Contents.h"

#include "updraft/base/Text.h"
#include "updraft/legacy/Charset.h"
#include "updraft/model/HelpRequest.h"

#include <algorithm>
#include <chrono>

namespace updraft::legacy
{

const char* Contents::name(Tab tab)
{
    static constexpr const char* kNames[kTabs] = { "Updates", "Get Software", "History", "This Computer", "Programs" };
    return kNames[int(tab)];
}

const std::vector<Contents::Column>& Contents::columns(Tab tab)
{
    static const std::vector<Column> kColumns[kTabs] =
    {
        {
            { "Product", 33 },
            { "Installed", 16 },
            { "Target", 16 },
            { "Channel", 15 },
            { "State", 20 }
        },
        {
            { "Name", 32 },
            { "Version", 13 },
            { "Category", 18 },
            { "Publisher", 18 },
            { "State", 19 }
        },
        {
            { "Ended", 22 },
            { "Product", 23 },
            { "Version", 13 },
            { "Result", 14 },
            { "Note", 28 }
        },
        {
            { "Name", 26 },
            { "Value", 74 }
        },
        {
            { "Program", 34 },
            { "Details", 48 },
            { "Memory", 18 }
        },
    };

    return kColumns[int(tab)];
}

void Contents::show(View view)
{
    const std::string before = selected();
    m_view = std::move(view);
    m_shelf.fill(std::move(m_view.packages));
    m_view.packages.clear();
    m_told = false;
    reselect(before);
}

void Contents::reselect(const std::string& name)
{
    const auto shown = products();
    const auto same = std::find_if(shown.begin(), shown.end(),
                                   [&](const View::Software* s)
                                   {
                                       return s->name == name;
                                   });
    m_row = same == shown.end() ? 0 : int(same - shown.begin());
}

void Contents::seek(Tab tab, const std::string& text)
{
    if (tab == Tab::Software)
    {
        return m_shelf.seek(text);
    }

    if (tab == Tab::Programs)
    {
        return m_running.seek(text);
    }

    const std::string before = selected();

    if (canSeek(tab))
    {
        m_sought[int(tab)] = base::Text::trimmed(text);
    }

    if (tab == Tab::Updates)
    {
        reselect(before);
    }
}

const std::string& Contents::sought(Tab tab) const
{
    return tab == Tab::Software ? m_shelf.sought() : tab == Tab::Programs ? m_running.sought() : m_sought[int(tab)];
}

std::string Contents::narrowed(Tab tab) const
{
    static constexpr const char* kFilters[] = { "Everything", "Installs", "Problems" };

    if (tab == Tab::Software)
    {
        return m_shelf.narrowed();
    }

    return tab == Tab::History ? kFilters[int(m_filter)] : tab == Tab::Programs ? "All programs" : "All products";
}

std::string Contents::words(const View::Software& s)
{
    return s.name + "\n" + s.installed + "\n" + s.target + "\n" + s.channel + "\n" + s.state.text;
}

std::string Contents::words(const View::Event& e)
{
    return e.when + "\n" + e.product + "\n" + e.version + "\n" + e.result.text + "\n" + e.note;
}

std::vector<const View::Software*> Contents::products() const
{
    std::vector<const View::Software*> out;

    for (const View::Software& s : m_view.software)
    {
        if (Shelf::has(words(s), sought(Tab::Updates)))
        {
            out.push_back(&s);
        }
    }

    return out;
}

void Contents::read(std::string_view statusIni)
{
    View view = View::fromIni(statusIni);

    if (statusIni.empty())
    {
        view.subtitle = "last checked never";
        view.status = { View::Tone::Neutral, "Not checked yet" };
    }

    show(std::move(view));
}

std::vector<Contents::Row> Contents::rows(Tab tab) const
{
    const auto shown = [](const std::string& s)
    {
        return s.empty() ? std::string("-") : s;
    };

    std::vector<Row> out;

    if (tab == Tab::Updates)
    {
        for (const View::Software* s : products())
        {
            out.push_back({ s->name, shown(s->installed), shown(s->target), s->channel, s->state.text });
        }
    }

    for (int i = 0; tab == Tab::Software && i < m_shelf.count(); ++i)
    {
        const View::Package& p = m_shelf.at(i);
        out.push_back(
        {
            p.name, shown(p.version), p.category, p.publisher,
            p.mark() == SoftwareOffer::Mark::Nothing ? "" : p.state.text
        });
    }

    if (tab == Tab::History)
    {
        for (const View::Event& e : m_view.history)
        {
            if (passes(e))
            {
                out.push_back({ e.when, e.product, e.version, e.result.text, e.note });
            }
        }
    }

    if (tab == Tab::Computer)
    {
        for (const auto& [name, value] : m_view.facts)
        {
            out.push_back({ name, value });
        }
    }

    if (tab == Tab::Programs)
    {
        for (const Program* p : m_running.shown())
        {
            out.push_back({ p->name, p->window, Running::size(p->bytes) });
        }
    }

    return out;
}

void Contents::look(Programs& programs)
{
    if (!m_programs || (!m_view.programs && m_view.services.empty()))
    {
        return m_running.fill(std::vector<Program>());
    }

    auto all = programs.list(m_view.services);

    if (all && !m_view.programs)
    {
        all->erase(std::remove_if(all->begin(), all->end(),
                                  [](const Program& p)
                                  {
                                      return !p.service;
                                  }),
                   all->end());
    }

    m_running.fill(std::move(all));
}

std::string Contents::endButton() const
{
    const Program* p = m_running.chosen();
    return p && p->service ? "Restart..." : m_running.forces() ? "Force..." : "End...";
}

void Contents::choose(int row)
{
    m_shelf.choose(row);
    m_told = true;
}

Contents::Button Contents::mainButton(Tab tab) const
{
    const View::Package* p = m_shelf.chosen();

    if (tab == Tab::Computer)
    {
        return { Action::Help, m_view.help ? "Ask for Help..." : "" };
    }

    if (tab == Tab::Programs)
    {
        return { Action::End, m_view.programs || !m_view.services.empty() ? endButton() : "" };
    }

    if (tab == Tab::Updates)
    {
        return { Action::Install, "Install Now" };
    }

    if (tab != Tab::Software || !p)
    {
        return { Action::Get, {} };
    }

    return { p->first == "Ask..." ? Action::Ask : Action::Get, p->first };
}

Contents::Detail Contents::detail(Tab tab) const
{
    if (tab == Tab::Programs)
    {
        return aboutProgram();
    }

    const bool shelf = tab == Tab::Software;

    if (!m_view.error.empty() && !(shelf && m_told))
    {
        return { View::Tone::Danger, "Could not finish", m_view.error, {} };
    }

    if (tab == Tab::Computer)
    {
        return aboutComputer();
    }

    const View::Package* p = m_shelf.chosen();
    if (shelf)
    {
        return p ? Detail{ p->state.tone, p->name, p->summary + (p->summary.empty() ? "" : "\n") + p->text, {} }
                 : Detail
                 {
                     View::Tone::Neutral,
                     m_shelf.count() > 0 ? "Nothing is selected" : m_shelf.nothing(),
                     {},
                     {}
                 };
    }

    const View::Software* s = product();
    return s ? Detail{ s->state.tone, s->title, s->text, s->notes }
             : Detail
             {
                 View::Tone::Neutral,
                 m_view.software.empty() ? "No managed software yet" : "Nothing matches",
                 {},
                 {}
             };
}

Contents::Detail Contents::aboutProgram() const
{
    using Tone = View::Tone;

    if (!m_view.programs && m_view.services.empty())
    {
        return { Tone::Neutral, "Turned off", "The fleet or this computer's settings turned this list off.", {} };
    }

    const Program* p = m_running.chosen();

    if (!p)
    {
        return { Tone::Neutral, m_running.shown().empty() ? m_running.nothing() : "Nothing is selected", {}, {} };
    }

    if (!m_running.trouble().empty())
    {
        return { Tone::Danger, p->name, m_running.trouble(), {} };
    }

    if (!p->fixed.empty())
    {
        return { Tone::Neutral, p->name, p->fixed, {} };
    }

    if (m_running.asked())
    {
        return
        {
            Tone::Warning,
            p->name,
            std::string("It was asked to close and is still there. It may be asking what to save.") +
                (p->force ? "" : " This system cannot force it."),
            {}
        };
    }

    return { Tone::Neutral, p->name, p->window, {} };
}

Contents::Detail Contents::aboutComputer() const
{
    std::string text = m_view.healthText;

    if (m_view.help && !m_onlyLooks.empty())
    {
        text += (text.empty() ? "" : "\n") + m_onlyLooks;
    }

    return { m_view.health.tone, m_view.health.text.empty() ? "This computer" : m_view.health.text, text, {} };
}

std::vector<std::string> Contents::subjects()
{
    std::vector<std::string> out;

    for (const HelpRequest::Subject& s : HelpRequest::subjects())
    {
        out.push_back(s.text);
    }

    return out;
}

std::string Contents::status() const
{
    return isBusy() ? m_bars.said() : m_view.status.text;
}

void Contents::busy(const std::string& what)
{
    m_bars = {};
    m_bars.working(what);
}

bool Contents::readProgress(std::string_view file)
{
    const auto now = isBusy() ? Bars::read(file) : std::nullopt;

    if (!now || *now == m_bars)
    {
        return false;
    }

    m_bars = *now;
    return true;
}

bool Contents::canWithPackage(Action action) const
{
    const View::Package* p = m_shelf.chosen();

    if (!p)
    {
        return false;
    }

    return action == Action::Remove ? p->canRemove
                                    : p->can && !p->first.empty() && (action == Action::Ask) == (p->first == "Ask...");
}

bool Contents::can(Action action) const
{
    if (action == Action::End)
    {
        return m_running.canEnd(); // the client has no part in it
    }

    if (isBusy())
    {
        return false;
    }

    switch (action)
    {
    case Action::Help:
        return m_view.help && m_onlyLooks.empty();
    case Action::Check:
        return true;
    case Action::UpdateAll:
        return m_view.canUpdate;
    case Action::Pause:
        return !m_view.paused;
    case Action::Resume:
        return m_view.paused;
    case Action::Get:
    case Action::Remove:
    case Action::Ask:
        return canWithPackage(action);
    default:
        break;
    }

    const View::Software* s = product();

    if (!s)
    {
        return false;
    }

    switch (action)
    {
    case Action::NextWindow:
        return s->canWindow;
    case Action::AtTime:
        return s->canLater;
    case Action::Skip:
        return !s->skipped && (s->canLater || s->canInstall);
    case Action::OfferAgain:
        return s->skipped;
    case Action::Channel:
        return !s->channel.empty();
    case Action::Reinstall:
        return s->canReinstall;
    case Action::RollBack:
        return !s->previous.empty();
    default:
        return s->canInstall;
    }
}

Contents::Task Contents::task(Action action, const std::string& answer) const
{
    const std::string name = selected();
    const View::Package* p = m_shelf.chosen();
    const std::string id = p ? p->id : std::string(), about = p ? p->name : std::string();
    std::string time = answer;
    std::replace(time.begin(), time.end(), ' ', 'T'); // one word on a command line

    switch (action)
    {
    case Action::Check:
        return { { "check" }, "Checking" };
    case Action::UpdateAll:
        return { { "install-all" }, "Installing updates" };
    case Action::Pause:
        return { { "pause" }, "Pausing" };
    case Action::Resume:
        return { { "resume" }, "Resuming" };
    case Action::NextWindow:
        return { { "later", name, "window" }, "Saving" };
    case Action::AtTime:
        return { { "later", name, time }, "Saving" };
    case Action::Skip:
        return { { "skip", name }, "Saving" };
    case Action::OfferAgain:
        return { { "unskip", name }, "Saving" };
    case Action::Channel:
        return { { "channel", name, answer }, "Checking" };
    case Action::Reinstall:
        return { { "reinstall", name }, "Installing " + name };
    case Action::RollBack:
        return { { "rollback", name }, "Rolling back " + name };
    case Action::Get:
        return { { "get", id }, "Installing " + about };
    case Action::Remove:
        return { { "remove", id }, "Removing " + about };
    case Action::Ask:
        return
        {
            answer.empty() ? std::vector<std::string>{ "ask", id } : std::vector<std::string>{ "ask", id, answer },
            "Asking for " + about
        };
    case Action::Help:
    {
        std::vector<std::string> words{ "ask-help", HelpRequest::subjects().at(std::size_t(m_subject)).code };

        if (!answer.empty())
        {
            words.push_back(answer);
        }

        return { words, "Asking for help" };
    }
    case Action::End:
        return {};
    case Action::Install:
        break;
    }

    return { { "install", name }, "Installing " + name };
}

std::optional<Contents::Question> Contents::question(Action action, base::TimePoint now) const
{
    if (action == Action::End && m_running.canEnd())
    {
        const Program& program = *m_running.chosen();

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

        if (m_running.forces())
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

    if (action == Action::Help)
    {
        const HelpRequest::Subject& about = HelpRequest::subjects().at(std::size_t(m_subject));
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

    const View::Package* p = m_shelf.chosen();

    if (action == Action::Remove && p)
    {
        return Question
        {
            "Remove",
            "Remove " + p->name + "? It is removed for everyone who uses this computer.",
            "Remove",
            {},
            false
        };
    }

    if (action == Action::Ask && p)
    {
        return Question
        {
            "Ask for Software",
            "Ask for " + p->name + ". An administrator sees this computer's ID and your note (optional):",
            "Ask",
            {},
            true,
            true
        };
    }

    const View::Software* s = product();

    if (!s || action >= Action::Get)
    {
        return std::nullopt;
    }

    if (action == Action::AtTime)
    {
        return Question
        {
            "Install Later",
            "Install " + s->name + " " + s->target + " at (year-month-day hour:minute):",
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
            "Get " + s->name + " from the channel:",
            "Change",
            s->channel,
            true
        };
    }

    if (action == Action::RollBack)
    {
        return Question
        {
            "Roll Back",
            "Go back from " + s->name + " " + s->installed + " to " + s->previous + "? " + s->installed +
                " is then skipped.",
            "Roll Back",
            {},
            false
        };
    }

    return std::nullopt;
}

std::string Contents::problem(Action action, const std::string& answer, base::TimePoint now, bool needed)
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
        return answer.size() <= kMaxNote &&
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

int Contents::ready() const
{
    return int(std::count_if(m_view.software.begin(), m_view.software.end(),
                             [](const View::Software& s)
                             {
                                 return s.canInstall && !s.skipped;
                             }));
}

bool Contents::passes(const View::Event& e) const
{
    if (!Shelf::has(words(e), sought(Tab::History)))
    {
        return false;
    }

    if (m_filter == Filter::Installs)
    {
        return e.result.tone == View::Tone::Success;
    }

    return m_filter == Filter::Everything || e.result.tone != View::Tone::Success;
}

const View::Event* Contents::event(int row) const
{
    for (const View::Event& e : m_view.history)
    {
        if (passes(e) && row-- == 0)
        {
            return &e;
        }
    }

    return nullptr;
}

std::string Contents::copied(int row) const
{
    const View::Event* e = event(row);
    return e ? e->when + "  " + e->product + " " + e->version + "  " + e->result.text +
                   (e->note.empty() ? "" : "  " + e->note)
             : std::string();
}

const View::Software* Contents::product() const
{
    const auto shown = products();
    return m_row < int(shown.size()) ? shown[std::size_t(m_row)] : nullptr;
}

void Contents::select(int row)
{
    m_row = std::clamp(row, 0, std::max(0, int(products().size()) - 1));
}

std::string Contents::selected() const
{
    return product() ? product()->name : std::string();
}

} // namespace updraft::legacy
