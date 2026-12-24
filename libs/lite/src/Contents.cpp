#include "updraft/lite/Contents.h"

#include <algorithm>
#include <chrono>

namespace updraft::lite {

const char *Contents::name(Tab tab)
{
    static constexpr const char *kNames[kTabs] = {"Updates", "History", "This Computer"};
    return kNames[int(tab)];
}

const std::vector<Contents::Column> &Contents::columns(Tab tab)
{
    static const std::vector<Column> kColumns[kTabs] = {
        {{"Product", 33}, {"Installed", 16}, {"Target", 16}, {"Channel", 15}, {"State", 20}},
        {{"Ended", 22}, {"Product", 23}, {"Version", 13}, {"Result", 14}, {"Note", 28}},
        {{"Name", 26}, {"Value", 74}},
    };
    return kColumns[int(tab)];
}

void Contents::show(View view)
{
    const std::string before = selected();
    m_view = std::move(view);
    const auto same = std::find_if(m_view.software.begin(), m_view.software.end(), [&](const View::Software &s) { return s.name == before; });
    m_row = same == m_view.software.end() ? 0 : int(same - m_view.software.begin());
}

void Contents::read(std::string_view statusIni)
{
    View view = View::fromIni(statusIni);
    if (statusIni.empty()) {
        view.subtitle = "last checked never";
        view.status = {View::Tone::Neutral, "Not checked yet"};
    }
    show(std::move(view));
}

std::vector<Contents::Row> Contents::rows(Tab tab) const
{
    const auto shown = [](const std::string &s) { return s.empty() ? std::string("-") : s; };
    std::vector<Row> out;
    if (tab == Tab::Updates)
        for (const View::Software &s : m_view.software) out.push_back({s.name, shown(s.installed), shown(s.target), s.channel, s.state.text});
    if (tab == Tab::History)
        for (const View::Event &e : m_view.history)
            if (passes(e)) out.push_back({e.when, e.product, e.version, e.result.text, e.note});
    if (tab == Tab::Computer)
        for (const auto &[name, value] : m_view.facts) out.push_back({name, value});
    return out;
}

Contents::Detail Contents::detail() const
{
    if (!m_view.error.empty()) return {View::Tone::Danger, "Could not finish", m_view.error, {}};
    const View::Software *s = product();
    return s ? Detail{s->state.tone, s->title, s->text, s->notes} : Detail{View::Tone::Neutral, "No managed software yet", {}, {}};
}

std::string Contents::status() const { return isBusy() ? m_bars.said() : m_view.status.text; }

void Contents::busy(const std::string &what)
{
    m_bars = {};
    m_bars.working(what);
}

bool Contents::readProgress(std::string_view file)
{
    const auto now = isBusy() ? Bars::read(file) : std::nullopt;
    if (!now || *now == m_bars) return false;
    m_bars = *now;
    return true;
}

bool Contents::can(Action action) const
{
    if (isBusy()) return false;
    switch (action) {
    case Action::Check: return true;
    case Action::UpdateAll: return m_view.canUpdate;
    case Action::Pause: return !m_view.paused;
    case Action::Resume: return m_view.paused;
    default: break;
    }
    const View::Software *s = product();
    if (!s) return false;
    switch (action) {
    case Action::NextWindow: return s->canWindow;
    case Action::AtTime: return s->canLater;
    case Action::Skip: return !s->skipped && (s->canLater || s->canInstall);
    case Action::OfferAgain: return s->skipped;
    case Action::Channel: return !s->channel.empty();
    case Action::Reinstall: return s->canReinstall;
    case Action::RollBack: return !s->previous.empty();
    default: return s->canInstall;
    }
}

Contents::Task Contents::task(Action action, const std::string &answer) const
{
    const std::string name = selected();
    std::string time = answer;
    std::replace(time.begin(), time.end(), ' ', 'T');   // one word on a command line
    switch (action) {
    case Action::Check: return {{"check"}, "Checking"};
    case Action::UpdateAll: return {{"install-all"}, "Installing updates"};
    case Action::Pause: return {{"pause"}, "Pausing"};
    case Action::Resume: return {{"resume"}, "Resuming"};
    case Action::NextWindow: return {{"later", name, "window"}, "Saving"};
    case Action::AtTime: return {{"later", name, time}, "Saving"};
    case Action::Skip: return {{"skip", name}, "Saving"};
    case Action::OfferAgain: return {{"unskip", name}, "Saving"};
    case Action::Channel: return {{"channel", name, answer}, "Checking"};
    case Action::Reinstall: return {{"reinstall", name}, "Installing " + name};
    case Action::RollBack: return {{"rollback", name}, "Rolling back " + name};
    case Action::Install: break;
    }
    return {{"install", name}, "Installing " + name};
}

std::optional<Contents::Question> Contents::question(Action action, base::TimePoint now) const
{
    const View::Software *s = product();
    if (!s) return std::nullopt;
    if (action == Action::AtTime) return Question{"Install Later", "Install " + s->name + " " + s->target + " at (year-month-day hour:minute):", "Save", Engine::when(now + std::chrono::hours(12)), true};
    if (action == Action::Channel) return Question{"Channel", "Get " + s->name + " from the channel:", "Change", s->channel, true};
    if (action == Action::RollBack) return Question{"Roll Back", "Go back from " + s->name + " " + s->installed + " to " + s->previous + "? " + s->installed + " is then skipped.", "Roll Back", {}, false};
    return std::nullopt;
}

std::string Contents::problem(Action action, const std::string &answer, base::TimePoint now)
{
    std::string why;
    if (action == Action::AtTime && !Engine::laterTime(answer, now, &why)) return why;
    if (action != Action::Channel) return {};
    const auto plain = [](unsigned char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '-' || c == '_' || c == '.'; };
    return !answer.empty() && answer.size() <= 80 && std::all_of(answer.begin(), answer.end(), plain) ? std::string() : "Letters, digits, - _ and . only";
}

int Contents::ready() const
{
    return int(std::count_if(m_view.software.begin(), m_view.software.end(), [](const View::Software &s) { return s.canInstall && !s.skipped; }));
}

bool Contents::passes(const View::Event &e) const
{
    if (m_filter == Filter::Installs) return e.result.tone == View::Tone::Success;
    return m_filter == Filter::Everything || e.result.tone != View::Tone::Success;
}

const View::Event *Contents::event(int row) const
{
    for (const View::Event &e : m_view.history)
        if (passes(e) && row-- == 0) return &e;
    return nullptr;
}

std::string Contents::copied(int row) const
{
    const View::Event *e = event(row);
    return e ? e->when + "  " + e->product + " " + e->version + "  " + e->result.text + (e->note.empty() ? "" : "  " + e->note) : std::string();
}

const View::Software *Contents::product() const { return m_row < int(m_view.software.size()) ? &m_view.software[std::size_t(m_row)] : nullptr; }
void Contents::select(int row) { m_row = std::clamp(row, 0, std::max(0, int(m_view.software.size()) - 1)); }
std::string Contents::selected() const { return product() ? product()->name : std::string(); }

} // namespace updraft::lite
