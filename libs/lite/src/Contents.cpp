#include "updraft/lite/Contents.h"

#include <algorithm>

namespace updraft::lite {

const char *Contents::name(Tab tab)
{
    static constexpr const char *kNames[kTabs] = {"Software", "History", "Agent"};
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
    if (tab == Tab::Software)
        for (const View::Software &s : m_view.software) out.push_back({s.name, shown(s.installed), shown(s.target), s.channel, s.state.text});
    if (tab == Tab::History)
        for (const View::Event &e : m_view.history) out.push_back({e.when, e.product, e.version, e.result.text, e.note});
    if (tab == Tab::Agent)
        for (const auto &[name, value] : m_view.facts) out.push_back({name, value});
    return out;
}

Contents::Detail Contents::detail() const
{
    if (!m_view.error.empty()) return {View::Tone::Danger, "Could not finish", m_view.error, {}};
    const View::Software *s = product();
    return s ? Detail{s->state.tone, s->title, s->text, s->notes} : Detail{View::Tone::Neutral, "No managed software yet", {}, {}};
}

std::string Contents::status() const { return isBusy() ? m_busy + "..." : m_view.status.text; }

bool Contents::can(Action action) const
{
    if (isBusy()) return false;
    if (action == Action::UpdateAll) return m_view.canUpdate;
    return action == Action::Check || (product() && product()->canInstall);
}

Contents::Task Contents::task(Action action) const
{
    if (action == Action::Check) return {{"check"}, "Checking"};
    if (action == Action::UpdateAll) return {{"install-all"}, "Installing updates"};
    return {{"install", selected()}, "Installing " + selected()};
}

const View::Software *Contents::product() const { return m_row < int(m_view.software.size()) ? &m_view.software[std::size_t(m_row)] : nullptr; }
void Contents::select(int row) { m_row = std::clamp(row, 0, std::max(0, int(m_view.software.size()) - 1)); }
std::string Contents::selected() const { return product() ? product()->name : std::string(); }

} // namespace updraft::lite
