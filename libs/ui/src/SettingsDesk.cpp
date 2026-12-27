#include "updraft/ui/SettingsDesk.h"

#include "updraft/base/Process.h"
#include "updraft/model/SystemWords.h"
#include "updraft/settings/LocalSettings.h"
#include "updraft/settings/SettingPart.h"
#include "updraft/settings/SettingsFor.h"
#include "updraft/settings/SettingShape.h"
#include "updraft/settings/SettingWords.h"
#include "updraft/settings_ui/SettingName.h"
#include "updraft/ui_style/Theme.h"

#include <QCoreApplication>
#include <QPointer>
#include <QThreadPool>

#include <algorithm>
#include <filesystem>
#include <utility>

namespace updraft::ui
{

using base::Json;
using settings::LocalSettings;
using settings::SettingRows;
using settings::SettingShape;
using settings::SettingWords;
using settings_ui::SettingName;
using ui_style::Tone;
using Type = SettingsSchema::Type;

namespace
{

constexpr int kStale = 4; // agent::OwnFile::Stale

}

QString SettingsDesk::q(const std::string& s)
{
    return QString::fromStdString(s);
}

Json SettingsDesk::ask(const std::string& program)
{
    base::Process::Options options;
    options.timeoutMs = 30000;
    return Json::parse(base::Process::run(program, { "setting-choices" }, options).output).value_or(Json());
}

SettingsDesk::SettingsDesk(const QStringList& agents, QObject* parent)
    : QObject(parent),
      m_rows({ "group", "text", "value", "from", "control", "on", "options", "option", "able", "changed" }),
      m_form(nullptr, settings_ui::SettingForm::ThisComputer),
      m_look(&ask)
{
    for (const QString& name : agents)
    {
        auto agent = std::make_unique<Agent>();
        agent->name = name.toStdString();
        agent->client = std::make_unique<client::SettingsClient>(m_reactor, agent->name);
        agent->client->onChanged(
            [this, one = agent.get()]
            {
                heard(one);
            });
        m_agents.push_back(std::move(agent));
    }

    const auto onJoined = [this](const QString& text)
    {
        say(text, int(Tone::Success));
        again();
    };

    connect(&m_join, &JoinForm::joined, this, onJoined);
}

void SettingsDesk::start()
{
    for (const auto& a : m_agents)
    {
        a->client->start();
    }
}

void SettingsDesk::again()
{
    for (const auto& a : m_agents)
    {
        a->client->refresh();
    }
}

void SettingsDesk::heard(Agent* a)
{
    if (a->client->problem().empty())
    {
        a->drafts.rows(SettingRows::fromJson(a->view()["settings"]));
    }

    const QString undone = q(a->view()["undone"].asString());
    if (undone.isEmpty())
    {
        a->undone.clear();
    }
    else if (a == current() && undone != a->undone)
    {
        m_said.clear(); // that it was saved is no longer so
    }

    refill();
}

std::vector<SettingsDesk::Agent*> SettingsDesk::seen() const
{
    std::vector<Agent*> all;

    for (const auto& a : m_agents)
    {
        if (a->client->connected() || !a->view().isNull())
        {
            all.push_back(a.get());
        }
    }

    return all;
}

SettingsDesk::Agent* SettingsDesk::current() const
{
    const auto all = seen();
    const auto hasName = [this](const Agent* a)
    {
        return a->name == m_agent;
    };

    const auto it = std::ranges::find_if(all, hasName);
    return it != all.end() ? *it : all.empty() ? nullptr : all.front();
}

QStringList SettingsDesk::agents() const
{
    QStringList names;

    for (const Agent* a : seen())
    {
        names << (a->everybody() ? tr("Everybody here") : tr("Only me"));
    }

    return names;
}

int SettingsDesk::agent() const
{
    const auto all = seen();
    return int(std::ranges::find(all, current()) - all.begin());
}

void SettingsDesk::setAgent(int index)
{
    const auto all = seen();

    if (index < 0 || index >= int(all.size()) || all[std::size_t(index)] == current() || m_busy)
    {
        return;
    }

    m_agent = all[std::size_t(index)]->name;
    m_chosen.clear();
    refill();
}

SettingsDesk::State SettingsDesk::state() const
{
    const Agent* agent = current();

    if (!agent)
    {
        return Off;
    }

    if (!agent->client->problem().empty())
    {
        return Failed;
    }

    if (!agent->drafts.rows())
    {
        return agent->view().isNull() ? Loading : Failed;
    }

    if (m_rows.count() > 0)
    {
        return Filled;
    }

    return m_search.trimmed().isEmpty() ? Empty : NoMatch;
}

QString SettingsDesk::problem() const
{
    const Agent* agent = current();
    return !agent                             ? QString()
           : agent->client->problem().empty() ? tr("The updater and this window are of different versions.")
                                              : q(agent->client->problem());
}

const settings::SettingRow* SettingsDesk::rowOf(const std::string& path) const
{
    const Agent* agent = current();
    return agent ? agent->drafts.find(path) : nullptr;
}

bool SettingsDesk::fits(const Row& r, const Now& n) const
{
    if ((m_filter == Here && n.source != Source::Here) || (m_filter == FromFleet && n.source != Source::Fleet) ||
        (m_filter == Kept && n.source != Source::Kept))
    {
        return false;
    }

    const auto words = SettingName::of(r.path);
    const QString all = words.section + u' ' + words.name + u' ' + q(r.path);
    const QStringList wanted = m_search.simplified().split(u' ', Qt::SkipEmptyParts);
    const auto matches = [&](const QString& w)
    {
        return all.contains(w, Qt::CaseInsensitive);
    };

    return std::ranges::all_of(wanted, matches);
}

QString SettingsDesk::words(const std::string& path, const Json& value)
{
    const auto* any = LocalSettings::any(path);

    if (const auto* local = LocalSettings::find(path); local && local->secret && !value.isNull())
    {
        return tr("Set"); // also one just typed
    }

    return any && !value.isNull() ? q(SettingWords::line(*any, value)) : QString();
}

QString SettingsDesk::fromText(Source s)
{
    switch (s)
    {
    case Source::Default:
        return tr("Default");
    case Source::Here:
        return tr("This computer");
    case Source::Fleet:
        return tr("Fleet");
    case Source::Kept:
        break;
    }

    return tr("Kept here");
}

QVariantMap SettingsDesk::shown(const Row& setting) const
{
    const Now inForce = now(setting);
    const auto* any = LocalSettings::any(setting.path);
    const auto name = SettingName::of(setting.path);
    const auto* local = LocalSettings::find(setting.path);
    const bool secret = local && local->secret;
    const bool fixed = local && *local->fixed;
    const Control control = fixed || !inForce.sure      ? Other
                            : any->type == Type::Flag   ? Flag
                            : any->type == Type::Choice ? Choice
                                                        : Other;
    QStringList options;
    int option = -1;

    if (control == Choice)
    {
        const auto chosen = std::ranges::find(any->choices, inForce.value.asString());
        option = chosen == any->choices.end() ? -1 : int(chosen - any->choices.begin());
        options = choiceWords(setting.path, any->choices);
    }

    QString value = !inForce.sure ? tr("Default") : words(setting.path, inForce.value);

    if (setting.path == "root_certificate" && !inForce.value.isNull())
    {
        value = q(current()->view()["root"].asString()).left(16);
    }

    if (value.isEmpty())
    {
        value = secret ? tr("Not set") : tr("None");
    }

    return
    {
        { "key", q(setting.path) },
        { "group", name.section },
        { "text", name.name },
        { "value", value },
        { "from", stands(setting).isEmpty() ? fromText(inForce.source) : stands(setting) },
        { "control", int(control) },
        { "on", inForce.value.asBool() },
        { "options", options },
        { "option", option },
        { "able", whyNotChange(&setting).isEmpty() },
        { "changed", current()->drafts.changed(setting.path) }
    };
}

QStringList SettingsDesk::choiceWords(const std::string& path, const std::vector<std::string>& choices)
{
    QStringList all;

    for (const std::string& choice : choices)
    {
        all << q(SettingWords::choice(path, choice));
    }

    return all;
}

// Only when it isn't as it should be: then that is what somebody looks for in the list.
QString SettingsDesk::stands(const Row& r)
{
    const auto matches = [](const auto& s)
    {
        return s.second.is == SystemState::Is::InPlace;
    };

    const bool fine = std::ranges::all_of(r.system, matches);
    return fine ? QString() : q(SystemWords::sum(r.system));
}

QList<QVariantMap> SettingsDesk::fitting() const
{
    const Agent* agent = current();

    if (!agent || !agent->drafts.rows())
    {
        return {};
    }

    std::vector<std::pair<std::size_t, QVariantMap>> found; // with the place of its section

    const auto& sections = SettingWords::sections();
    for (const Row& setting : agent->drafts.rows()->rows)
    {
        if (!fits(setting, now(setting)))
        {
            continue;
        }

        const auto section = std::ranges::find(sections, SettingWords::of(setting.path).section);
        found.emplace_back(std::size_t(section - sections.begin()), shown(setting));
    }

    const auto isBefore = [](const auto& a, const auto& b)
    {
        return a.first < b.first;
    };

    std::ranges::stable_sort(found, isBefore);
    QList<QVariantMap> all;

    for (auto& [section, setting] : found)
    {
        all << std::move(setting);
    }

    return all;
}

void SettingsDesk::refill()
{
    m_rows.put(fitting());

    if (!rowOf(m_chosen.toStdString()))
    {
        m_chosen.clear();
    }

    emit changed();
}

void SettingsDesk::setFilter(int filter)
{
    if (filter < All || filter > Kept || std::exchange(m_filter, filter) == filter)
    {
        return;
    }

    refill();
}

void SettingsDesk::setSearch(const QString& text)
{
    if (std::exchange(m_search, text) != text)
    {
        refill();
    }
}

void SettingsDesk::choose(const QString& path)
{
    if (path == m_chosen || !rowOf(path.toStdString()))
    {
        return;
    }

    m_chosen = path;
    emit changed();
}

QString SettingsDesk::title() const
{
    if (!row())
    {
        return {};
    }

    const auto words = SettingName::of(row()->path);
    return words.section + QStringLiteral(": ") + words.name;
}

QStringList SettingsDesk::about() const
{
    const Row* currentRow = row();

    if (!currentRow)
    {
        return {};
    }

    const Now currentNow = now(*currentRow);
    QStringList all;

    if (currentRow->path == "root_certificate")
    {
        all << tr("Fingerprint: %1").arg(q(current()->view()["root"].asString()));
    }

    if (!currentRow->fleet.isNull())
    {
        all << tr("The fleet: %1").arg(words(currentRow->path, currentRow->fleet));
    }

    if (!currentNow.own.isNull() && currentNow.source != Source::Here && currentRow->path != "root_certificate")
    {
        all << tr("This computer: %1").arg(words(currentRow->path, currentNow.own));
    }

    if (!currentRow->lock.empty() && currentRow->lock != currentRow->path)
    {
        all << (currentRow->lock == "*" ? tr("Everything is kept from the fleet here.")
                                        : tr("Kept with all of “%1”.").arg(q(currentRow->lock)));
    }

    for (const std::string& line : SystemWords::lines(currentRow->system, 5))
    {
        all << q(line);
    }

    if (const QString why = whyNotChange(); !why.isEmpty())
    {
        all << why;
    }

    return all;
}

QString SettingsDesk::whyNotChange(const Row* r) const
{
    if (!r)
    {
        return tr("Choose a setting.");
    }

    if (m_busy)
    {
        return tr("Saving");
    }

    return q(current()->drafts.whyNot(*r, current()->view()["fleet"].asBool()));
}

bool SettingsDesk::opens() const
{
    const Row* currentRow = row();
    const auto* any = currentRow ? LocalSettings::any(currentRow->path) : nullptr;
    return any && (any->type != Type::Flag || !now(*currentRow).sure);
}

QString SettingsDesk::whyNotClear() const
{
    if (const QString why = whyNotChange(); !why.isEmpty())
    {
        return why;
    }

    return now(*row()).own.isNull() ? tr("Nothing is set here.") : QString();
}

bool SettingsDesk::keeps() const
{
    return row() && now(*row()).source == Source::Kept;
}

bool SettingsDesk::canKeep() const
{
    const Row* currentRow = row();
    return currentRow && !m_busy && SettingsSchema::find(currentRow->path) && currentRow->path != "assigned" &&
           (keeps() || current()->view()["fleet"].asBool());
}

void SettingsDesk::put(const std::string& path, const Json& value)
{
    current()->drafts.set(path, value);
    refill();
}

void SettingsDesk::set(const QString& path, bool on)
{
    const Row* row = rowOf(path.toStdString());

    if (!row || !whyNotChange(row).isEmpty())
    {
        return refill(); // the switch goes back
    }

    m_chosen = path;
    put(row->path, on);
}

void SettingsDesk::pick(const QString& path, int option)
{
    const Row* row = rowOf(path.toStdString());
    const auto* any = row ? LocalSettings::any(row->path) : nullptr;

    if (!any || !whyNotChange(row).isEmpty() || option < 0 || option >= int(any->choices.size()))
    {
        return refill();
    }

    m_chosen = path;
    put(row->path, any->choices[std::size_t(option)]);
}

void SettingsDesk::change()
{
    const Row* currentRow = row();

    if (!currentRow || !whyNotChange().isEmpty())
    {
        return;
    }

    const Now currentNow = now(*currentRow);
    const auto* any = LocalSettings::any(currentRow->path);

    if (!opens())
    {
        return put(currentRow->path, !currentNow.value.asBool());
    }

    m_form.begin(*any, currentNow.value, current()->everybody() ? tr("Everybody at this computer") : tr("Only me"), {},
                 [this, path = currentRow->path](const Json& value)
                 {
                     put(path, value);
                     m_form.answer({});
                 });
    lookAround(current());
    offer();
}

// Asked for once, when somebody changes the first setting.
void SettingsDesk::lookAround(Agent* a)
{
    const std::string program = a->view()["program"].asString();

    if (program.empty() || std::exchange(a->looked, true))
    {
        return;
    }

    auto err = [self = QPointer(this), look = m_look, program, name = a->name]
    {
        const Json known = look(program);
        auto markKnown = [self, known, name]
        {
            if (!self)
            {
                return;
            }

            for (const auto& one : self->m_agents)
            {
                if (one->name == name)
                {
                    one->known = known;
                }
            }

            self->offer();
        };

        QMetaObject::invokeMethod(qApp, std::move(markKnown), Qt::QueuedConnection);
    };

    QThreadPool::globalInstance()->start(std::move(err));
}

void SettingsDesk::offer()
{
    const Agent* agent = current();

    if (!agent || agent->known.isNull())
    {
        return;
    }

    QMap<QString, QStringList> all;

    for (const auto& [path, names] : agent->known.object())
    {
        QStringList words;

        for (const Json& n : names.array())
        {
            words << q(n.asString());
        }

        if (q(path) == m_form.path())
        {
            all[path == "self_service.admin" ? QStringLiteral("=name") : QString()] = words;
        }

        if (path == "netboot.address" && m_form.path() == u"nearby")
        {
            all[QStringLiteral("serve.bind")] = words;
        }
    }

    m_form.know(all);
}

void SettingsDesk::clear()
{
    if (!whyNotClear().isEmpty())
    {
        return;
    }

    current()->drafts.clear(row()->path);
    refill();
}

void SettingsDesk::keep()
{
    if (!canKeep() || keeps())
    {
        return;
    }

    current()->drafts.keep(row()->path);
    refill();
}

void SettingsDesk::giveBack()
{
    if (!canKeep() || !keeps())
    {
        return;
    }

    current()->drafts.giveBack(row()->path);
    refill();
}

int SettingsDesk::waiting() const
{
    return current() ? int(current()->drafts.count()) : 0;
}

bool SettingsDesk::asksFirst() const
{
    return !current() || current()->everybody();
}

QString SettingsDesk::whyNotSave() const
{
    if (m_busy)
    {
        return tr("Saving");
    }

    if (waiting() == 0)
    {
        return tr("Nothing is changed.");
    }

    return current()->client->connected() ? QString() : tr("The updater is not running.");
}

// The agent is asked first whether it would take them, so that nobody gives a password for nothing.
void SettingsDesk::save()
{
    if (!whyNotSave().isEmpty())
    {
        return;
    }

    const std::string text = current()->drafts.edit().dump();
    const std::string name = current()->name;
    m_busy = true;
    say({}, int(Tone::Neutral));
    refill();
    current()->client->check(Json::parse(text).value_or(Json()),
                             [this, name, text](const ipc::Reply& r)
                             {
                                 const std::string why = r.error.empty() ? r.result["problem"].asString() : r.error;

                                 if (why.empty())
                                 {
                                     return apply(name, text);
                                 }

                                 m_busy = false;
                                 say(tr("Not saved: %1").arg(q(why)), int(Tone::Danger));
                                 refill();
                             });
}

void SettingsDesk::apply(const std::string& name, const std::string& text)
{
    const auto hasName = [&](const auto& a)
    {
        return a->name == name;
    };

    const auto it = std::ranges::find_if(m_agents, hasName);
    const Agent& agent = **it;
    AgentHelper::Job job
    {
        agent.view()["program"].asString(),
        "settings-apply",
        "--changes",
        { "--config", agent.view()["config"].asString() },
        text,
        tr("Updraft wants to change its settings.").toStdString(),
        agent.everybody()
    };

    auto err = [self = QPointer(this), name](const AgentHelper::Result& r)
    {
        if (self)
        {
            self->applied(name, r);
        }
    };

    AgentHelper::start(m_run, std::move(job), std::move(err));
}

void SettingsDesk::applied(const std::string& name, const AgentHelper::Result& r)
{
    m_busy = false;

    for (const auto& a : m_agents)
    {
        if (a->name == name && r.ok)
        {
            a->drafts.discard();
        }
    }

    if (r.ok)
    {
        say(tr("Saved. In force once the current work ends."), int(Tone::Success));
    }
    else if (r.denied)
    {
        say(tr("Not saved: an administrator has to allow it."), int(Tone::Warning));
    }
    else if (r.code == kStale)
    {
        say(tr("Not saved: the settings were changed meanwhile. Look at them and save again."), int(Tone::Warning));
    }
    else
    {
        say(tr("Not saved: %1").arg(r.output.empty() ? tr("updraftd did not say why.") : q(r.output)),
            int(Tone::Danger));
    }

    again();
    refill();
}

void SettingsDesk::discard()
{
    if (!current() || m_busy)
    {
        return;
    }

    current()->drafts.discard();
    refill();
}

void SettingsDesk::say(const QString& text, int tone)
{
    m_said = text;
    m_saidTone = tone;
    emit changed();
}

QString SettingsDesk::said() const
{
    const Agent* agent = current();

    if (!m_said.isEmpty() || !agent)
    {
        return m_said;
    }

    const QString undone = q(agent->view()["undone"].asString());
    return undone.isEmpty() || undone == agent->undone
               ? QString()
               : tr("The last change was taken back, the updater did not start with it: %1").arg(undone);
}

int SettingsDesk::saidTone() const
{
    return m_said.isEmpty() ? int(Tone::Danger) : m_saidTone;
}

void SettingsDesk::dismiss()
{
    if (m_said.isEmpty() && current())
    {
        current()->undone = q(current()->view()["undone"].asString());
    }

    say({}, int(Tone::Neutral));
}

QString SettingsDesk::whyNotJoin() const
{
    const Agent* agent = current();

    if (!agent || agent->view().isNull())
    {
        return AgentHelper::installed().empty() ? tr("The updater is not on this computer.") : QString();
    }

    const std::string program = std::filesystem::path(agent->view()["program"].asString()).stem().string();
    return program == "updraftd" ? QString() : tr("The updater inside this window can't.");
}

void SettingsDesk::beginJoin()
{
    if (!whyNotJoin().isEmpty())
    {
        return;
    }

    const Agent* agent = current();
    const bool runs = agent && !agent->view().isNull();
    m_join.about(runs ? agent->view()["program"].asString() : AgentHelper::installed(),
                 runs ? agent->view()["config"].asString() : std::string(), !runs || agent->everybody());
    m_join.begin();
}

} // namespace updraft::ui
