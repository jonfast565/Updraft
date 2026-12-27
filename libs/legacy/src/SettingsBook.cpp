#include "updraft/legacy/SettingsBook.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Text.h"
#include "updraft/legacy/Address.h"
#include "updraft/legacy/Cli.h"
#include "updraft/legacy/OwnFile.h"
#include "updraft/model/SystemWords.h"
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

}

std::string SettingsBook::dayName(const std::string& day)
{
    const auto it = std::find(std::begin(kDays), std::end(kDays), day);
    return it == std::end(kDays) ? day : kDayNames[it - std::begin(kDays)];
}

void SettingsBook::read(std::string_view shown)
{
    const Json parsed = Json::parse(shown).value_or(Json());
    m_root = parsed["root"].asString();
    m_problem = parsed.isNull() ? "The settings show here once Updraft has checked." : parsed["problem"].asString();
    m_fleet = parsed["fleet"].asBool();
    m_https = parsed["https"].asBool();
    m_paths = Paths(parsed["paths"].asString() == "windows"   ? Paths::Style::Windows
                    : parsed["paths"].asString() == "classic" ? Paths::Style::Classic
                                                              : Paths::Style::Posix);
    m_drafts.rows(SettingRows::fromJson(parsed["settings"]));

    if (m_level != Level::Settings && !m_drafts.find(entry()->path))
    {
        close();
    }

    if (first())
    {
        choose(m_row);
    }
}

std::vector<const SettingsBook::Row*> SettingsBook::rows() const
{
    std::vector<const Row*> all;

    if (!m_drafts.rows())
    {
        return all;
    }

    for (const std::string& section : SettingWords::sections())
    {
        addRows(section, &all);
    }

    return all;
}

void SettingsBook::addRows(const std::string& section, std::vector<const Row*>* all) const
{
    for (const Row& row : m_drafts.rows()->rows)
    {
        if (SettingWords::of(row.path).section == section && fits(row))
        {
            all->push_back(&row);
        }
    }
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

    if (!m_drafts.rows())
    {
        return all;
    }

    for (const std::string& section : SettingWords::sections())
    {
        const auto isInSection = [&](const Row& row)
        {
            return SettingWords::of(row.path).section == section;
        };

        if (std::any_of(m_drafts.rows()->rows.begin(), m_drafts.rows()->rows.end(), isInSection))
        {
            all.push_back(out(section));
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

    const std::string text = v.isNull() ? std::string() : SettingWords::line(*LocalSettings::any(r.path), v);
    return text.empty() ? "None" : text;
}

// What the operating system is to have: only when it isn't so, that is what somebody looks for in the list.
bool SettingsBook::fine(const Row& r)
{
    const auto matches = [](const auto& s)
    {
        return s.second.is == SystemState::Is::InPlace;
    };

    return std::all_of(r.system.begin(), r.system.end(), matches);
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
        for (const Row* row : rows())
        {
            all.push_back(line(*row));
        }
    }

    if (m_level == Level::Entries)
    {
        for (const auto& row : m_editor.rows())
        {
            all.push_back({ out(row.text), out(row.line), {} });
        }
    }

    if (m_level == Level::Fields)
    {
        for (const auto& field : fields())
        {
            all.push_back({ out(field.label), out(textOf(field)), {} });
        }
    }

    if (m_level != Level::Ticks)
    {
        return all;
    }

    for (const Tick& tick : m_ticks)
    {
        all.push_back({ out(dayName(tick.name)), tick.on ? "Yes" : "No", {} });
    }

    if (!fixedNames())
    {
        all.push_back({ "Another", out(m_new), {} });
    }

    return all;
}

std::string SettingsBook::textOf(const Editor::Field& field)
{
    if (field.kind == SettingPart::Choice)
    {
        return field.choices[std::size_t(field.choice)];
    }

    if (field.kind == SettingPart::Secret)
    {
        return field.set || !field.text.empty() ? "Set" : "Not set";
    }

    if (field.kind != SettingPart::Days)
    {
        return Text::replaceAll(field.text, "\n", ", ");
    }

    std::string text;

    for (const std::string& day : Text::split(field.text, ' '))
    {
        if (!day.empty())
        {
            text += (text.empty() ? "" : ", ") + dayName(day);
        }
    }

    return text;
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
    const Row* currentRow = row();
    m_editor =
        currentRow ? Editor(*LocalSettings::any(currentRow->path), m_drafts.now(*currentRow).value, kOld) : Editor();
}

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
    Field field;

    if (m_level == Level::Entries || m_row < 0)
    {
        return field;
    }

    if (first())
    {
        return settingField();
    }

    if (m_level == Level::Ticks)
    {
        if (another())
        {
            return { Control::Text, "Another", false, {}, -1, out(m_new), false, true };
        }

        const Tick& tick = m_ticks[std::size_t(m_row)];
        return { Control::Check, out(dayName(tick.name)), tick.on, {}, -1, {}, false, true };
    }

    const auto one = fields()[std::size_t(m_row)];
    field.label = out(one.label);

    if (one.kind == SettingPart::Days || one.kind == SettingPart::Lines || one.kind == SettingPart::Block)
    {
        return field;
    }

    field.control = one.kind == SettingPart::Choice ? Control::Choice : Control::Text;

    for (const std::string& choice : one.choices)
    {
        field.choices.push_back(out(choice));
    }

    field.choice = one.choice;
    field.text = out(one.text);
    field.secret = one.kind == SettingPart::Secret;
    return field;
}

// The same in the first list: only a setting without parts has one.
SettingsBook::Field SettingsBook::settingField() const
{
    Field field;
    const Row* chosen = row();
    const auto now = m_drafts.now(*chosen);
    const Kind kind = m_editor.kind();

    const auto* local = LocalSettings::find(chosen->path);
    if ((kind != Kind::Options && kind != Kind::Text) || (local && *local->fixed))
    {
        return field;
    }

    field.label = out(SettingWords::of(chosen->path).name);
    field.can = whyNot(*chosen).empty();
    const bool flag = entry()->type == Type::Flag;
    field.control = kind == Kind::Text ? Control::Text : flag ? Control::Check : Control::Choice;
    field.on = now.value.asBool();
    field.text = out(m_editor.text());

    if (kind == Kind::Options && !flag)
    {
        for (const std::string& word : m_editor.optionWords())
        {
            field.choices.push_back(out(word));
        }
    }

    field.choice = m_editor.option();
    return field;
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
        return partProblem(name);
    }

    const auto hasName = [&](const Tick& tick)
    {
        return tick.name == name;
    };

    if (std::any_of(m_ticks.begin(), m_ticks.end(), hasName))
    {
        return "That name is there already.";
    }

    return SettingCheck::text(entry()->path, name, kOld);
}

std::string SettingsBook::partProblem(const std::string& name) const
{
    for (const SettingPart& part : m_editor.shape()->parts)
    {
        if (part.key == (m_part == Editor::kValue ? "" : m_part) && part.check)
        {
            return part.check(name);
        }
    }

    return {};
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

        if (const Row* currentRow = row())
        {
            return out(aboutRow(*currentRow));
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
        const auto field = fields()[std::size_t(m_row)];

        if (!field.problem.empty())
        {
            return out(field.problem);
        }

        if (field.kind == SettingPart::Secret && field.set && field.text.empty())
        {
            return "Set. Type a new one to replace it.";
        }

        return out(field.hint.empty() ? m_editor.whyNot() : field.hint);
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
    const Field currentField = field();
    if (!currentField.can || currentField.control != Control::Choice || choice < 0 ||
        choice >= int(currentField.choices.size()))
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
    const Field currentField = field();
    if (!currentField.can || currentField.control != Control::Text || typed == currentField.text)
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

std::vector<SettingsBook::Button> SettingsBook::buttons() const
{
    if (first())
    {
        const Row* currentRow = row();

        if (!currentRow)
        {
            return {};
        }

        const bool can = whyNot(*currentRow).empty();
        const Kind kind = m_editor.kind();
        const auto now = m_drafts.now(*currentRow);
        std::vector<Button> all;
        const auto* local = LocalSettings::find(currentRow->path);

        if (local && *local->fixed)
        {
            return {};
        }

        if (kind != Kind::Options && kind != Kind::Text)
        {
            all.push_back({ Do::Open, "Change...", can });
        }

        if (currentRow->path == "applications")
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
        auto matches = [what](const Button& b)
        {
            return b.what == what && b.can;
        };

        return std::any_of(all.begin(), all.end(), std::move(matches));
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

    if (part.empty())
    {
        addNames();
    }

    for (const auto& field : fields())
    {
        if (!part.empty() && field.key == part)
        {
            addTicks(field);
        }
    }

    m_level = Level::Ticks;
    choose(0);
}

// What this computer has to choose from, and what is chosen besides.
void SettingsBook::addNames()
{
    const auto known = m_known.find(entry()->path);
    for (const std::string& name : known != m_known.end() ? known->second : SettingCheck::known(*entry()))
    {
        const auto& now = m_editor.names();
        m_ticks.push_back({ name, std::find(now.begin(), now.end(), name) != now.end() });
    }

    for (const std::string& name : m_editor.names())
    {
        const auto hasName = [&](const Tick& tick)
        {
            return tick.name == name;
        };

        if (std::none_of(m_ticks.begin(), m_ticks.end(), hasName))
        {
            m_ticks.push_back({ name, true });
        }
    }
}

void SettingsBook::addTicks(const Editor::Field& field)
{
    if (field.kind == SettingPart::Days)
    {
        const auto now = Text::split(field.text, ' ');
        for (const char* day : kDays)
        {
            m_ticks.push_back({ day, std::find(now.begin(), now.end(), day) != now.end() });
        }

        return;
    }

    for (const std::string& line : Text::split(field.text, '\n'))
    {
        if (!Text::trimmed(line).empty())
        {
            m_ticks.push_back({ line, true });
        }
    }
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
        const auto hasKey = [&](const auto& f)
        {
            return f.key == part;
        };

        return choose(int(std::find_if(all.begin(), all.end(), hasKey) - all.begin()));
    }

    if (m_level == Level::Fields && m_editor.listed())
    {
        const auto all = m_editor.rows();
        m_level = Level::Entries;
        const auto hasId = [&](const auto& e)
        {
            return e.id == m_editor.chosen();
        };

        return choose(int(std::find_if(all.begin(), all.end(), hasId) - all.begin()));
    }

    const Json value = m_editor.value();

    if (value.isNull())
    {
        // a name that only the whole setting can't have
        m_said = m_editor.whyNot();
        return;
    }

    m_drafts.set(entry()->path, value);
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
        all += entryTitle();
    }

    for (const auto& field : fields())
    {
        if (!m_part.empty() && field.key == m_part)
        {
            all += ": " + field.label;
        }
    }

    return out(all);
}

std::string SettingsBook::entryTitle() const
{
    std::string all;

    for (const auto& row : m_editor.rows())
    {
        if (row.id == m_editor.chosen())
        {
            all += ": " + row.text;
        }
    }

    return all;
}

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
