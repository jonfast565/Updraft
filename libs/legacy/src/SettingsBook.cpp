#include "updraft/legacy/SettingsBook.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Text.h"
#include "updraft/legacy/Address.h"
#include "updraft/legacy/Cli.h"
#include "updraft/legacy/OwnFile.h"
#include "updraft/settings/LocalSettings.h"
#include "updraft/settings/SettingCheck.h"
#include "updraft/settings/SettingWords.h"

#include <algorithm>
#include <iterator>
#include <utility>

namespace updraft::legacy
{

using base::Json;
using base::Text;
using settings::LocalSettings;
using settings::SettingCheck;
using settings::SettingPart;
using settings::SettingRows;
using settings::SettingShape;
using settings::SettingWords;
using Kind = settings::SettingEditor::Kind;
using Source = settings::SettingRow::Source;
using Type = SettingsSchema::Type;

namespace
{

constexpr auto kOld = settings::SettingsFor::OldClients;
constexpr const char* kViews[] = { "All settings", "Set here", "From the fleet", "Kept here" };
constexpr int kSections = int(std::size(kViews));
constexpr const char* kDays[] = { "mon", "tue", "wed", "thu", "fri", "sat", "sun" };
constexpr const char* kDayNames[] = { "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday", "Sunday" };
constexpr const char* kFrom[] = { "Default", "This computer", "Fleet", "Kept here" }; // by Source

std::string dayName(const std::string& day)
{
    const auto it = std::find(std::begin(kDays), std::end(kDays), day);
    return it == std::end(kDays) ? day : kDayNames[it - std::begin(kDays)];
}

}

void SettingsBook::read(std::string_view shown)
{
    const Json v = Json::parse(shown).value_or(Json());
    m_root = v["root"].asString();
    m_problem = v.isNull() ? "The settings show here once Updraft has checked." : v["problem"].asString();
    m_fleet = v["fleet"].asBool();
    m_https = v["https"].asBool();
    m_paths = Paths(v["paths"].asString() == "windows"   ? Paths::Style::Windows
                    : v["paths"].asString() == "classic" ? Paths::Style::Classic
                                                         : Paths::Style::Posix);
    m_drafts.rows(SettingRows::fromJson(v["settings"]));

    if (m_level != Level::Settings && !m_drafts.find(entry()->path))
    {
        close();
    }

    if (first())
    {
        choose(m_row);
    }
}

// ---- the first list

std::vector<const SettingsBook::Row*> SettingsBook::rows() const
{
    std::vector<const Row*> all;

    if (!m_drafts.rows())
    {
        return all;
    }

    for (const std::string& section : SettingWords::sections())
    {
        for (const Row& r : m_drafts.rows()->rows)
        {
            if (SettingWords::of(r.path).section == section && fits(r))
            {
                all.push_back(&r);
            }
        }
    }

    return all;
}

const SettingsBook::Row* SettingsBook::row() const
{
    const auto all = rows();
    const int at = first() ? m_row : m_top;
    return at >= 0 && at < int(all.size()) ? all[std::size_t(at)] : nullptr;
}

std::vector<std::string> SettingsBook::views() const
{
    std::vector<std::string> all(std::begin(kViews), std::end(kViews));

    if (m_drafts.rows())
    {
        for (const std::string& s : SettingWords::sections())
        {
            if (std::any_of(m_drafts.rows()->rows.begin(), m_drafts.rows()->rows.end(),
                            [&](const Row& r)
                            {
                                return SettingWords::of(r.path).section == s;
                            }))
            {
                all.push_back(out(s));
            }
        }
    }

    return all;
}

bool SettingsBook::fits(const Row& r) const
{
    if (m_view == 0)
    {
        return true;
    }

    const auto all = views();
    if (m_view >= kSections)
    {
        return m_view < int(all.size()) && out(SettingWords::of(r.path).section) == all[std::size_t(m_view)];
    }

    return m_drafts.now(r).source == (m_view == 1 ? Source::Here : m_view == 2 ? Source::Fleet : Source::Kept);
}

void SettingsBook::setView(int view)
{
    if (!first() || view < 0 || view >= int(views().size()))
    {
        return;
    }

    m_view = view;
    m_said.clear();
    choose(0);
}

std::string SettingsBook::value(const Row& r, const Json& v) const
{
    if (r.path == "root_certificate" && !m_root.empty())
    {
        return m_root.substr(0, 16);
    }

    const std::string s = v.isNull() ? std::string() : SettingWords::line(*LocalSettings::any(r.path), v);
    return s.empty() ? "None" : s;
}

// What the operating system is to have: only when it isn't so, that is what somebody looks for in the list.
bool SettingsBook::fine(const Row& r)
{
    return std::all_of(r.system.begin(), r.system.end(),
                       [](const auto& s)
                       {
                           return s.second.is == SystemState::Is::InPlace;
                       });
}

SettingsBook::Line SettingsBook::line(const Row& r) const
{
    const auto words = SettingWords::of(r.path);
    const auto now = m_drafts.now(r);
    return
    {
        out(m_view < kSections ? words.section + ": " + words.name : words.name),
        out(now.sure ? value(r, now.value) : "Default"),
        m_drafts.changed(r.path) ? "Not saved"
        : !fine(r)               ? SystemWords::sum(r.system)
                                 : kFrom[int(now.source)]
    };
}

std::vector<SettingsBook::Line> SettingsBook::lines() const
{
    std::vector<Line> all;

    if (first())
    {
        for (const Row* r : rows())
        {
            all.push_back(line(*r));
        }
    }

    if (m_level == Level::Entries)
    {
        for (const auto& e : m_editor.rows())
        {
            all.push_back({ out(e.text), out(e.line), {} });
        }
    }

    if (m_level == Level::Fields)
    {
        for (const auto& f : fields())
        {
            std::string v = f.kind == SettingPart::Choice   ? f.choices[std::size_t(f.choice)]
                            : f.kind == SettingPart::Secret ? f.set || !f.text.empty() ? "Set" : "Not set"
                                                            : Text::replaceAll(f.text, "\n", ", ");

            if (f.kind == SettingPart::Days)
            {
                v.clear();

                for (const std::string& d : Text::split(f.text, ' '))
                {
                    if (!d.empty())
                    {
                        v += (v.empty() ? "" : ", ") + dayName(d);
                    }
                }
            }

            all.push_back({ out(f.label), out(v), {} });
        }
    }

    if (m_level != Level::Ticks)
    {
        return all;
    }

    for (const Tick& t : m_ticks)
    {
        all.push_back({ out(dayName(t.name)), t.on ? "Yes" : "No", {} });
    }

    if (!fixedNames())
    {
        all.push_back({ "Another", out(m_new), {} });
    }

    return all;
}

void SettingsBook::choose(int row)
{
    const int most = int(lines().size()) - 1;

    if (row != m_row)
    {
        m_said.clear();
    }

    m_row = std::clamp(row, most < 0 ? -1 : 0, most);
    m_bad = false; // what was typed and can't be used goes
    m_new.clear();

    if (first())
    {
        again();
    }

    if (m_level != Level::Entries)
    {
        return;
    }

    const auto all = m_editor.rows();
    if (m_row >= 0)
    {
        m_editor.choose(all[std::size_t(m_row)].id);
    }
}

void SettingsBook::again()
{
    const Row* r = row();
    m_editor = r ? Editor(*LocalSettings::any(r->path), m_drafts.now(*r).value, kOld) : Editor();
}

// ---- the field

std::string SettingsBook::whyNot(const Row& r) const
{
    if (!m_onlyLooks.empty())
    {
        return m_onlyLooks;
    }

    return m_busy ? "Saving" : m_drafts.whyNot(r, m_fleet);
}

SettingsBook::Field SettingsBook::field() const
{
    Field f;

    if (m_level == Level::Entries || m_row < 0)
    {
        return f;
    }

    if (first())
    {
        const Row* r = row();
        const auto now = m_drafts.now(*r);
        const Kind kind = m_editor.kind();

        const auto* local = LocalSettings::find(r->path);
        if ((kind != Kind::Options && kind != Kind::Text) || (local && *local->fixed))
        {
            return f;
        }

        f.label = out(SettingWords::of(r->path).name);
        f.can = whyNot(*r).empty();
        const bool flag = entry()->type == Type::Flag;
        f.control = kind == Kind::Text ? Control::Text : flag ? Control::Check : Control::Choice;
        f.on = now.value.asBool();
        f.text = out(m_editor.text());

        if (kind == Kind::Options && !flag)
        {
            for (const std::string& w : m_editor.optionWords())
            {
                f.choices.push_back(out(w));
            }
        }

        f.choice = m_editor.option();
        return f;
    }

    if (m_level == Level::Ticks)
    {
        if (another())
        {
            return { Control::Text, "Another", false, {}, -1, out(m_new), false, true };
        }

        const Tick& t = m_ticks[std::size_t(m_row)];
        return { Control::Check, out(dayName(t.name)), t.on, {}, -1, {}, false, true };
    }

    const auto one = fields()[std::size_t(m_row)];
    f.label = out(one.label);

    if (one.kind == SettingPart::Days || one.kind == SettingPart::Lines || one.kind == SettingPart::Block)
    {
        return f;
    }

    f.control = one.kind == SettingPart::Choice ? Control::Choice : Control::Text;

    for (const std::string& c : one.choices)
    {
        f.choices.push_back(out(c));
    }

    f.choice = one.choice;
    f.text = out(one.text);
    f.secret = one.kind == SettingPart::Secret;
    return f;
}

std::string SettingsBook::checkText(const std::string& text) const
{
    if (!m_editor.problem().empty())
    {
        return m_editor.problem();
    }

    std::string why;
    if (std::string_view(entry()->path) == "source.url")
    {
        return Address::parse(text, m_paths, &why, m_https) ? "" : m_editor.hint();
    }

    if (std::string_view(entry()->path) == "applications")
    {
        return m_paths.absolute(text) ? "" : "A folder's whole path.";
    }

    return {};
}

std::string SettingsBook::tickProblem() const
{
    const std::string name = Text::trimmed(m_new);

    if (name.empty())
    {
        return {};
    }

    if (!m_part.empty())
    {
        for (const SettingPart& p : m_editor.shape()->parts)
        {
            if (p.key == (m_part == Editor::kValue ? "" : m_part) && p.check)
            {
                return p.check(name);
            }
        }

        return {};
    }

    if (std::any_of(m_ticks.begin(), m_ticks.end(),
                    [&](const Tick& t)
                    {
                        return t.name == name;
                    }))
    {
        return "That name is there already.";
    }

    return SettingCheck::text(entry()->path, name, kOld);
}

std::string SettingsBook::aboutRow(const Row& r) const
{
    const auto now = m_drafts.now(r);
    std::vector<std::string> all;

    if (r.path == "root_certificate")
    {
        all.push_back("Fingerprint: " + m_root + ".");
    }

    if (!r.fleet.isNull())
    {
        all.push_back("The fleet: " + value(r, r.fleet) + ".");
    }

    if (!now.own.isNull() && now.source != Source::Here && r.path != "root_certificate")
    {
        all.push_back("This computer: " + value(r, now.own) + ".");
    }

    if (!r.lock.empty() && r.lock != r.path)
    {
        all.push_back(r.lock == "*" ? "Everything is kept from the fleet here."
                                    : "Kept with all of \"" + r.lock + "\".");
    }

    if (!fine(r))
    {
        for (const std::string& s : SystemWords::lines(r.system, 3))
        {
            all.push_back(s + ".");
        }
    }

    if (const std::string why = whyNot(r); !why.empty())
    {
        all.push_back(why);
    }
    else if (const std::string hint = m_editor.hint(); !hint.empty())
    {
        all.push_back(hint);
    }

    return Text::join(all, " ");
}

bool SettingsBook::wrong() const
{
    if (first())
    {
        return m_bad || (!m_said.empty() && m_said != "Saved.") || (m_row < 0 && !m_problem.empty());
    }

    if (!m_said.empty())
    {
        return true;
    }

    if (m_level == Level::Fields && m_row >= 0)
    {
        return !fields()[std::size_t(m_row)].problem.empty();
    }

    return m_level == Level::Ticks && !tickProblem().empty();
}

std::string SettingsBook::about() const
{
    if (first())
    {
        if (m_bad)
        {
            return out(checkText(Text::trimmed(m_editor.text())));
        }

        if (!m_said.empty())
        {
            return out(m_said);
        }

        if (const Row* r = row())
        {
            return out(aboutRow(*r));
        }

        return out(!m_problem.empty() ? m_problem
                   : m_view == 2      ? "The fleet has set nothing here."
                   : m_view == 3      ? "Nothing is kept from the fleet."
                                      : "Nothing is set here.");
    }

    if (!m_said.empty())
    {
        return out(m_said);
    }

    if (m_level == Level::Fields && m_row >= 0)
    {
        const auto f = fields()[std::size_t(m_row)];

        if (!f.problem.empty())
        {
            return out(f.problem);
        }

        if (f.kind == SettingPart::Secret && f.set && f.text.empty())
        {
            return "Set. Type a new one to replace it.";
        }

        return out(f.hint.empty() ? m_editor.whyNot() : f.hint);
    }

    if (m_level == Level::Ticks)
    {
        return out(!tickProblem().empty() ? tickProblem() : another() ? m_editor.hint() : std::string());
    }

    return out(m_editor.whyNot());
}

void SettingsBook::check(bool on)
{
    if (!field().can || field().control != Control::Check)
    {
        return;
    }

    m_said.clear();

    if (m_level == Level::Ticks)
    {
        m_ticks[std::size_t(m_row)].on = on;
        return;
    }

    m_drafts.set(row()->path, on);
    choose(m_row);
}

void SettingsBook::pick(int choice)
{
    const Field f = field();
    if (!f.can || f.control != Control::Choice || choice < 0 || choice >= int(f.choices.size()))
    {
        return;
    }

    m_said.clear();

    if (m_level == Level::Fields)
    {
        m_editor.setPart(fields()[std::size_t(m_row)].key, std::to_string(choice));
        return;
    }

    m_drafts.set(row()->path, m_editor.options()[std::size_t(choice)]);
    choose(m_row);
}

void SettingsBook::type(const std::string& typed)
{
    const Field f = field();
    if (!f.can || f.control != Control::Text || typed == f.text)
    {
        return;
    }

    const std::string text = in(typed);
    m_said.clear();

    if (m_level == Level::Ticks)
    {
        m_new = text;
        return;
    }

    if (m_level == Level::Fields)
    {
        m_editor.setPart(fields()[std::size_t(m_row)].key, text);
        return;
    }

    m_editor.setText(text);
    const std::string one = Text::trimmed(text);
    m_bad = !one.empty() && !checkText(one).empty();

    if (m_bad)
    {
        return;
    }

    if (one.empty())
    {
        m_drafts.clear(row()->path);
    }
    else
    {
        m_drafts.set(row()->path, m_editor.value());
    }
}

// ---- the buttons

std::vector<SettingsBook::Button> SettingsBook::buttons() const
{
    if (first())
    {
        const Row* r = row();

        if (!r)
        {
            return {};
        }

        const bool can = whyNot(*r).empty();
        const Kind kind = m_editor.kind();
        const auto now = m_drafts.now(*r);
        std::vector<Button> all;
        const auto* local = LocalSettings::find(r->path);

        if (local && *local->fixed)
        {
            return {};
        }

        if (kind != Kind::Options && kind != Kind::Text)
        {
            all.push_back({ Do::Open, "Change...", can });
        }

        if (r->path == "applications")
        {
            all.push_back({ Do::Choose, "Choose...", can });
        }

        all.push_back({ Do::Default, "Use Default", can && !now.own.isNull() });

        const bool kept = now.source == Source::Kept;
        if (!local && (kept || m_fleet))
        {
            all.push_back(
            {
                kept ? Do::GiveBack : Do::Keep, kept ? "Give Back to Fleet" : "Keep Own Value",
                !m_busy && m_onlyLooks.empty()
            });
        }

        return all;
    }

    if (m_level == Level::Entries)
    {
        return
        {
            { Do::Open, "Change...", m_row >= 0 },
            { Do::Add, "Add", m_editor.whyNotAdd().empty() },
            { Do::Remove, "Remove", m_row >= 0 }
        };
    }

    if (m_level == Level::Fields && m_row >= 0 && field().control == Control::Nothing)
    {
        return { { Do::Open, "Change...", true } };
    }

    if (m_level == Level::Ticks && another())
    {
        return { { Do::Add, "Add", !Text::trimmed(m_new).empty() && tickProblem().empty() } };
    }

    return {};
}

std::vector<SettingsBook::Button> SettingsBook::foot() const
{
    if (first())
    {
        return
        {
            { Do::Save, m_asks ? "Save..." : "Save", waiting() > 0 && !m_busy && !m_bad && m_onlyLooks.empty() },
            { Do::Discard, "Discard", (waiting() > 0 || m_bad) && !m_busy },
            { Do::Join, "Join a Fleet...", !m_busy && m_onlyLooks.empty() }
        };
    }

    const bool inside =
        !m_part.empty() ||
        (m_level == Level::Fields && m_editor.listed()); // of an entry: the entry's own list says whether all is well
    if (inside)
    {
        return { { Do::Done, "Done", true } };
    }

    const bool can = m_level == Level::Ticks || m_editor.whyNot().empty();
    return { { Do::Done, "Done", can }, { Do::Cancel, "Cancel", true } };
}

void SettingsBook::press(Do what)
{
    const auto offered = [what](const std::vector<Button>& all)
    {
        return std::any_of(all.begin(), all.end(),
                           [what](const Button& b)
                           {
                               return b.what == what && b.can;
                           });
    };

    if (!offered(buttons()) && !offered(foot()))
    {
        return;
    }

    m_said.clear();

    const std::string path = first() && row() ? row()->path : std::string();
    switch (what)
    {
    case Do::Open:
        return open();
    case Do::Default:
        m_drafts.clear(path);
        break;
    case Do::Keep:
        m_drafts.keep(path);
        break;
    case Do::GiveBack:
        m_drafts.giveBack(path);
        break;
    case Do::Discard:
        m_drafts.discard();
        break;
    case Do::Add:
        return add();
    case Do::Remove:
        return remove();
    case Do::Done:
        return done();
    case Do::Cancel:
        return close();
    case Do::Choose:
    case Do::Save:
    case Do::Join:
        return;
    }

    choose(m_row);
}

// ---- deeper lists

bool SettingsBook::fixedNames() const
{
    return kindOf() == "days" || (m_part.empty() && std::string_view(entry()->path) == "scripts.interpreters");
}

std::string SettingsBook::kindOf() const
{
    for (const auto& f : fields())
    {
        if (f.key == m_part)
        {
            return f.kind == SettingPart::Days ? "days" : "lines";
        }
    }

    return {};
}

void SettingsBook::open()
{
    if (m_level == Level::Fields)
    {
        return openTicks(fields()[std::size_t(m_row)].key);
    }

    if (m_level == Level::Entries)
    {
        m_level = Level::Fields;
        return choose(0);
    }

    m_top = m_row;

    if (m_editor.kind() == Kind::Names)
    {
        return openTicks({});
    }

    m_level = m_editor.listed() ? Level::Entries : Level::Fields;
    choose(0);
}

void SettingsBook::openTicks(const std::string& part)
{
    m_part = part;
    m_ticks.clear();
    const auto has = [this](const std::string& n)
    {
        return std::any_of(m_ticks.begin(), m_ticks.end(),
                           [&](const Tick& t)
                           {
                               return t.name == n;
                           });
    };

    if (part.empty())
    {
        const auto known = m_known.find(entry()->path);
        for (const std::string& n : known != m_known.end() ? known->second : SettingCheck::known(*entry()))
        {
            const auto& now = m_editor.names();
            m_ticks.push_back({ n, std::find(now.begin(), now.end(), n) != now.end() });
        }

        for (const std::string& n : m_editor.names())
        {
            if (!has(n))
            {
                m_ticks.push_back({ n, true });
            }
        }
    }

    for (const auto& f : fields())
    {
        if (part.empty() || f.key != part)
        {
            continue;
        }

        const auto now = Text::split(f.text, f.kind == SettingPart::Days ? ' ' : '\n');
        if (f.kind == SettingPart::Days)
        {
            for (const char* d : kDays)
            {
                m_ticks.push_back({ d, std::find(now.begin(), now.end(), d) != now.end() });
            }
        }
        else
        {
            for (const std::string& l : now)
            {
                if (!Text::trimmed(l).empty())
                {
                    m_ticks.push_back({ l, true });
                }
            }
        }
    }

    m_level = Level::Ticks;
    choose(0);
}

void SettingsBook::takeTicks()
{
    std::vector<std::string> on;

    for (const Tick& t : m_ticks)
    {
        if (t.on)
        {
            on.push_back(t.name);
        }
    }

    if (m_part.empty())
    {
        return m_editor.setNames(std::move(on));
    }

    m_editor.setPart(m_part, Text::join(on, kindOf() == "days" ? " " : "\n"));
}

void SettingsBook::add()
{
    if (m_level == Level::Entries)
    {
        m_editor.add();
        m_level = Level::Fields;
        return choose(0);
    }

    m_ticks.push_back({ Text::trimmed(m_new), true });
    choose(int(m_ticks.size())); // for the next one
}

void SettingsBook::remove()
{
    m_editor.remove();
    choose(m_row);
}

void SettingsBook::done()
{
    if (m_level == Level::Ticks)
    {
        takeTicks();
    }

    if (!m_part.empty())
    {
        const std::string part = std::exchange(m_part, {});
        m_level = Level::Fields;
        const auto all = fields();
        return choose(int(std::find_if(all.begin(), all.end(),
                                       [&](const auto& f)
                                       {
                                           return f.key == part;
                                       }) -
                          all.begin()));
    }

    if (m_level == Level::Fields && m_editor.listed())
    {
        const auto all = m_editor.rows();
        m_level = Level::Entries;
        return choose(int(std::find_if(all.begin(), all.end(),
                                       [&](const auto& e)
                                       {
                                           return e.id == m_editor.chosen();
                                       }) -
                          all.begin()));
    }

    const Json v = m_editor.value();

    if (v.isNull())
    { // a name that only the whole setting can't have
        m_said = m_editor.whyNot();
        return;
    }

    m_drafts.set(entry()->path, v);
    close();
}

void SettingsBook::close()
{
    m_level = Level::Settings;
    m_part.clear();
    m_ticks.clear();
    choose(m_top);
}

std::string SettingsBook::title() const
{
    if (first())
    {
        return "Settings";
    }

    const auto words = SettingWords::of(entry()->path);
    std::string all = words.section + ": " + words.name;

    if (m_editor.listed() && m_level != Level::Entries)
    {
        for (const auto& e : m_editor.rows())
        {
            if (e.id == m_editor.chosen())
            {
                all += ": " + e.text;
            }
        }
    }

    for (const auto& f : fields())
    {
        if (!m_part.empty() && f.key == m_part)
        {
            all += ": " + f.label;
        }
    }

    return out(all);
}

// ---- saving and joining

// Whatever the check after it said: the settings are saved, unless the client says that they are not.
void SettingsBook::ended(int code, std::string_view status)
{
    if (code == Cli::NotSaved || code == Cli::Usage)
    {
        return failed(in(View::fromIni(status).error));
    }

    if (const std::string why = Cli::explain(code); !why.empty())
    {
        return failed(why);
    }

    m_busy = false;
    m_drafts.discard();
    m_said = "Saved.";
}

void SettingsBook::failed(const std::string& why)
{
    m_busy = false;
    m_said = why.empty() ? "The settings are as they were." : why;
}

SettingsBook::Joining SettingsBook::joining(std::string_view file) const
{
    const auto o = file.size() > settings::SettingsEdit::kMaxBytes ? std::nullopt : Json::parse(file);

    if (const std::string why = OwnFile::joinProblem(o.value_or(Json())); !why.empty())
    {
        return { out(why), {} };
    }

    const auto root = base::Crypto::fromBase64Up((*o)["root_certificate"].asString(), 8192);

    if (!root)
    {
        return { "There is no fleet in that file.", {} };
    }

    std::string print;

    for (const char c : base::Crypto::sha256Hex(*root))
    {
        print += (print.size() % 5 == 4 ? " " : "") + std::string(1, c);
    }

    return { {}, "Is this the fingerprint they gave you? " + print };
}

} // namespace updraft::legacy
