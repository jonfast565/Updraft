#include "updraft/ui/SettingsDesk.h"

#include "updraft/base/Process.h"
#include "updraft/settings/LocalSettings.h"
#include "updraft/settings/SettingShape.h"
#include "updraft/settings/SettingWords.h"
#include "updraft/settings_ui/SettingName.h"
#include "updraft/ui_style/Theme.h"

#include <QPointer>
#include <QThreadPool>
#include <QCoreApplication>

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

QString q(const std::string& s)
{
    return QString::fromStdString(s);
}

constexpr int kStale = 4; // agent::OwnFile::Stale

Json ask(const std::string& program)
{
    base::Process::Options o;
    o.timeoutMs = 30000;
    return Json::parse(base::Process::run(program, { "setting-choices" }, o).output).value_or(Json());
}

}

SettingsDesk::SettingsDesk(const QStringList& agents, QObject* parent)
    : QObject(parent),
      m_rows({ "group", "text", "value", "from", "control", "on", "options", "option", "able", "changed" }),
      m_form(nullptr, settings_ui::SettingForm::ThisComputer),
      m_look(&ask)
{
    for (const QString& name : agents)
    {
        auto a = std::make_unique<Agent>();
        a->name = name.toStdString();
        a->client = std::make_unique<client::SettingsClient>(m_reactor, a->name);
        a->client->onChanged(
            [this, one = a.get()]
            {
                heard(one);
            });
        m_agents.push_back(std::move(a));
    }

    connect(&m_join, &JoinForm::joined, this,
            [this](const QString& text)
            {
                say(text, int(Tone::Success));
                again();
            });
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

// ---- which agent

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
    const auto it = std::find_if(all.begin(), all.end(),
                                 [this](const Agent* a)
                                 {
                                     return a->name == m_agent;
                                 });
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
    return int(std::find(all.begin(), all.end(), current()) - all.begin());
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
    const Agent* a = current();

    if (!a)
    {
        return Off;
    }

    if (!a->client->problem().empty())
    {
        return Failed;
    }

    if (!a->drafts.rows())
    {
        return a->view().isNull() ? Loading : Failed;
    }

    if (m_rows.count() > 0)
    {
        return Filled;
    }

    return m_search.trimmed().isEmpty() ? Empty : NoMatch;
}

QString SettingsDesk::problem() const
{
    const Agent* a = current();
    return !a                             ? QString()
           : a->client->problem().empty() ? tr("The updater and this window are of different versions.")
                                          : q(a->client->problem());
}

// ---- the list

const settings::SettingRow* SettingsDesk::rowOf(const std::string& path) const
{
    const Agent* a = current();
    return a ? a->drafts.find(path) : nullptr;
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
    return std::all_of(wanted.begin(), wanted.end(),
                       [&](const QString& w)
                       {
                           return all.contains(w, Qt::CaseInsensitive);
                       });
}

QString SettingsDesk::words(const std::string& path, const Json& value)
{
    const auto* e = LocalSettings::any(path);

    if (const auto* local = LocalSettings::find(path); local && local->secret && !value.isNull())
    {
        return tr("Set"); // also one just typed
    }

    return e && !value.isNull() ? q(SettingWords::line(*e, value)) : QString();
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

QVariantMap SettingsDesk::shown(const Row& r) const
{
    const Now n = now(r);
    const auto* e = LocalSettings::any(r.path);
    const auto name = SettingName::of(r.path);
    const auto* local = LocalSettings::find(r.path);
    const bool secret = local && local->secret, fixed = local && *local->fixed;
    const Control control = fixed || !n.sure          ? Other
                            : e->type == Type::Flag   ? Flag
                            : e->type == Type::Choice ? Choice
                                                      : Other;
    QStringList options;
    int option = -1;

    if (control == Choice)
    {
        for (const std::string& c : e->choices)
        {
            if (n.value.asString() == c)
            {
                option = int(options.size());
            }

            options << q(SettingWords::choice(r.path, c));
        }
    }

    QString value = !n.sure ? tr("Default") : words(r.path, n.value);

    if (r.path == "root_certificate" && !n.value.isNull())
    {
        value = q(current()->view()["root"].asString()).left(16);
    }

    if (value.isEmpty())
    {
        value = secret ? tr("Not set") : tr("None");
    }

    return
    {
        { "key", q(r.path) },
        { "group", name.section },
        { "text", name.name },
        { "value", value },
        { "from", stands(r).isEmpty() ? fromText(n.source) : stands(r) },
        { "control", int(control) },
        { "on", n.value.asBool() },
        { "options", options },
        { "option", option },
        { "able", whyNotChange(&r).isEmpty() },
        { "changed", current()->drafts.changed(r.path) }
    };
}

// Only when it isn't as it should be: then that is what somebody looks for in the list.
QString SettingsDesk::stands(const Row& r)
{
    const bool fine = std::all_of(r.system.begin(), r.system.end(),
                                  [](const auto& s)
                                  {
                                      return s.second.is == SystemState::Is::InPlace;
                                  });
    return fine ? QString() : q(SystemWords::sum(r.system));
}

void SettingsDesk::refill()
{
    const Agent* a = current();
    std::vector<std::pair<std::size_t, QVariantMap>> rows;

    const auto& sections = SettingWords::sections();
    if (a && a->drafts.rows())
    {
        for (const Row& r : a->drafts.rows()->rows)
        {
            if (!fits(r, now(r)))
            {
                continue;
            }

            const auto at = std::find(sections.begin(), sections.end(), SettingWords::of(r.path).section);
            rows.emplace_back(std::size_t(at - sections.begin()), shown(r));
        }
    }

    std::stable_sort(rows.begin(), rows.end(),
                     [](const auto& x, const auto& y)
                     {
                         return x.first < y.first;
                     });
    QList<QVariantMap> all;

    for (auto& r : rows)
    {
        all << std::move(r.second);
    }

    m_rows.put(all);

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

// ---- the chosen one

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
    const Row* r = row();

    if (!r)
    {
        return {};
    }

    const Now n = now(*r);
    QStringList all;

    if (r->path == "root_certificate")
    {
        all << tr("Fingerprint: %1").arg(q(current()->view()["root"].asString()));
    }

    if (!r->fleet.isNull())
    {
        all << tr("The fleet: %1").arg(words(r->path, r->fleet));
    }

    if (!n.own.isNull() && n.source != Source::Here && r->path != "root_certificate")
    {
        all << tr("This computer: %1").arg(words(r->path, n.own));
    }

    if (!r->lock.empty() && r->lock != r->path)
    {
        all << (r->lock == "*" ? tr("Everything is kept from the fleet here.")
                               : tr("Kept with all of “%1”.").arg(q(r->lock)));
    }

    for (const std::string& line : SystemWords::lines(r->system, 5))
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
    const Row* r = row();
    const auto* e = r ? LocalSettings::any(r->path) : nullptr;
    return e && (e->type != Type::Flag || !now(*r).sure);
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
    const Row* r = row();
    return r && !m_busy && SettingsSchema::find(r->path) && r->path != "assigned" &&
           (keeps() || current()->view()["fleet"].asBool());
}

void SettingsDesk::put(const std::string& path, const Json& value)
{
    current()->drafts.set(path, value);
    refill();
}

void SettingsDesk::set(const QString& path, bool on)
{
    const Row* r = rowOf(path.toStdString());

    if (!r || !whyNotChange(r).isEmpty())
    {
        return refill(); // the switch goes back
    }

    m_chosen = path;
    put(r->path, on);
}

void SettingsDesk::pick(const QString& path, int option)
{
    const Row* r = rowOf(path.toStdString());
    const auto* e = r ? LocalSettings::any(r->path) : nullptr;

    if (!e || !whyNotChange(r).isEmpty() || option < 0 || option >= int(e->choices.size()))
    {
        return refill();
    }

    m_chosen = path;
    put(r->path, e->choices[std::size_t(option)]);
}

void SettingsDesk::change()
{
    const Row* r = row();

    if (!r || !whyNotChange().isEmpty())
    {
        return;
    }

    const Now n = now(*r);
    const auto* e = LocalSettings::any(r->path);

    if (!opens())
    {
        return put(r->path, !n.value.asBool());
    }

    m_form.begin(*e, n.value, current()->everybody() ? tr("Everybody at this computer") : tr("Only me"), {},
                 [this, path = r->path](const Json& value)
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

    QThreadPool::globalInstance()->start(
        [self = QPointer(this), look = m_look, program, name = a->name]
        {
            const Json known = look(program);
            QMetaObject::invokeMethod(
                qApp,
                [self, known, name]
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
                },
                Qt::QueuedConnection);
        });
}

void SettingsDesk::offer()
{
    const Agent* a = current();

    if (!a || a->known.isNull())
    {
        return;
    }

    QMap<QString, QStringList> all;

    for (const auto& [path, names] : a->known.object())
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

// ---- saving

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

    const std::string text = current()->drafts.edit().dump(), name = current()->name;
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
    const auto it = std::find_if(m_agents.begin(), m_agents.end(),
                                 [&](const auto& a)
                                 {
                                     return a->name == name;
                                 });
    const Agent& a = **it;
    AgentHelper::Job job
    {
        a.view()["program"].asString(),
        "settings-apply",
        "--changes",
        { "--config", a.view()["config"].asString() },
        text,
        tr("Updraft wants to change its settings.").toStdString(),
        a.everybody()
    };

    AgentHelper::start(m_run, std::move(job),
                       [self = QPointer(this), name](const AgentHelper::Result& r)
                       {
                           if (self)
                           {
                               self->applied(name, r);
                           }
                       });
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
    const Agent* a = current();

    if (!m_said.isEmpty() || !a)
    {
        return m_said;
    }

    const QString undone = q(a->view()["undone"].asString());
    return undone.isEmpty() || undone == a->undone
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

// ---- joining

QString SettingsDesk::whyNotJoin() const
{
    const Agent* a = current();

    if (!a || a->view().isNull())
    {
        return AgentHelper::installed().empty() ? tr("The updater is not on this computer.") : QString();
    }

    const std::string program = std::filesystem::path(a->view()["program"].asString()).stem().string();
    return program == "updraftd" ? QString() : tr("The updater inside this window can't.");
}

void SettingsDesk::beginJoin()
{
    if (!whyNotJoin().isEmpty())
    {
        return;
    }

    const Agent* a = current();
    const bool runs = a && !a->view().isNull();
    m_join.about(runs ? a->view()["program"].asString() : AgentHelper::installed(),
                 runs ? a->view()["config"].asString() : std::string(), !runs || a->everybody());
    m_join.begin();
}

} // namespace updraft::ui
