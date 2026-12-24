#include "updraft/fleet_ui/CommandsDesk.h"
#include "updraft/fleet_ui/RemovedText.h"
#include "updraft/fleet_ui/ReviewDesk.h"
#include "updraft/fleet_ui/RolloutsPage.h"

namespace updraft::fleet_ui {

using ui_style::Tone;

CommandsDesk::CommandsDesk(ConsoleCore *core, QObject *parent)
    : QObject(parent), m_core(core), m_list({"text", "line", "tone", "when"}), m_facts({"name", "value"}), m_waiting({"text", "line", "tone"}), m_waitingFacts({"name", "value"}), m_output(core)
{
    for (const auto signal : {&QtFleetClient::commandsChanged, &QtFleetClient::machinesChanged}) connect(core->client(), signal, this, &CommandsDesk::refresh);
    connect(core->pending(), &PendingWatcher::changed, this, &CommandsDesk::refreshWaiting);
    connect(core->session(), &SessionController::changed, this, &CommandsDesk::changed);
    refresh();
    refreshWaiting();
}

CommandsDesk::State CommandsDesk::stateOf(const QJsonObject &c, int targeted)
{
    if (RolloutsPage::tripped(c)) return {tr("High failure rate"), Tone::Danger};
    if (const int n = c.value(u"running").toInt(); n > 0) return {tr("Running on %1").arg(n), Tone::Accent};
    if (targeted > 0 && ResultsDesk::looksComplete(c, targeted) && !c.value(u"expired").toBool()) {
        const int failed = c.value(u"failed").toInt() + c.value(u"refused").toInt();
        return failed ? State{tr("Done, %1 did not do it").arg(failed), Tone::Warning} : State{tr("Done"), Tone::Success};
    }
    return c.value(u"expired").toBool() ? State{tr("Expired"), Tone::Neutral} : State{tr("In progress"), Tone::Accent};
}

QString CommandsDesk::whom(const QJsonObject &c, const QJsonArray &machines)
{
    const QJsonObject t = c.value(u"targets").toObject();
    PushTarget to{t.value(u"all").toBool(), {}, {}};
    for (const QJsonValue &g : t.value(u"host_groups").toArray()) to.groups.push_back(g.toString().toStdString());
    for (const QJsonValue &m : t.value(u"machines").toArray()) to.machines.push_back(m.toString().toStdString());
    const QString who = PushAgain::whom(to, machines);
    return who.isEmpty() ? who : who.at(0).toUpper() + who.mid(1);
}

QJsonObject CommandsDesk::command() const
{
    for (const QJsonValue &v : m_core->client()->commands())
        if (v[u"id"].toString() == m_chosen) return v.toObject();
    return {};
}

CommandsDesk::State CommandsDesk::state(const QJsonObject &c) const { return stateOf(c, ResultsDesk::targeted(c, m_core->client()->machines())); }

void CommandsDesk::refresh()
{
    const QJsonArray machines = m_core->client()->machines();
    QList<QVariantMap> rows;
    for (const QJsonValue &v : m_core->client()->commands()) {
        const QJsonObject c = v.toObject();
        const State s = state(c);
        const QDateTime sent = QDateTime::fromString(c.value(u"received").toString(), Qt::ISODate).toLocalTime();
        rows << QVariantMap{{"key", c.value(u"id").toString()}, {"text", RolloutsPage::describe(c)}, {"line", s.text}, {"tone", int(s.tone)}, {"when", QLocale().toString(sent, tr("MMM d, HH:mm"))}};
    }
    m_list.put(rows);
    if (m_list.rowOf(m_chosen) < 0) m_chosen = rows.isEmpty() ? QString() : rows.first().value(QStringLiteral("key")).toString();
    const QJsonObject c = command();
    QList<QVariantMap> facts;
    const auto fact = [&facts](const char *key, const QString &name, const QString &value) { if (!value.isEmpty()) facts << QVariantMap{{"key", QLatin1String(key)}, {"name", name}, {"value", value}}; };
    if (!c.isEmpty()) {
        fact("for", tr("For"), whom(c, machines));
        fact("applied", tr("Applied"), QString::number(c.value(u"applied").toInt()));
        fact("failed", tr("Failed"), QString::number(c.value(u"failed").toInt()));
        fact("refused", tr("Refused"), QString::number(c.value(u"refused").toInt()));
        fact("sent", tr("Sent"), m_list.rows()[m_list.rowOf(m_chosen)].value(QStringLiteral("when")).toString());
    }
    m_facts.put(facts);
    m_output.watch(m_shown && hasOutput() ? m_chosen : QString());
    emit changed();
}

void CommandsDesk::setShown(bool on)
{
    if (on == m_shown) return;
    m_shown = on;
    refresh();
}

void CommandsDesk::choose(const QString &id)
{
    if (id == m_chosen) return;
    m_chosen = id;
    refresh();
}

QString CommandsDesk::title() const { return m_chosen.isEmpty() ? QString() : RolloutsPage::describe(command()); }
QString CommandsDesk::status() const { return m_chosen.isEmpty() ? QString() : state(command()).text; }
int CommandsDesk::tone() const { return m_chosen.isEmpty() ? int(Tone::Neutral) : int(state(command()).tone); }
QString CommandsDesk::kept() const { return RemovedText::kept(m_core->client()->commandsAnswer(), tr("Finished commands")); }
QString CommandsDesk::whyNot() const { return m_core->session()->gate()->may("operator") ? QString() : m_core->session()->gate()->why("operator"); }
bool CommandsDesk::mayRepeat() const { return PushAgain::repeatable(command()); }
bool CommandsDesk::mayRetry() const { return mayRepeat() && command().value(u"failed").toInt() > 0; }
bool CommandsDesk::mayRollBack() const { return command().value(u"action").toString() == u"install"; }

QString CommandsDesk::caution() const
{
    return RolloutsPage::tripped(command()) ? tr("It fails on at least %1% of the machines that answered.").arg(int(RolloutsPage::kFailureThreshold * 100)) : QString();
}

void CommandsDesk::showResults() { if (!m_chosen.isEmpty()) m_core->resultsDesk()->open({m_chosen}); }
void CommandsDesk::sendAgain() { if (mayRepeat() && m_core->operatorOrSay()) m_core->pushAgain()->again(m_chosen); }
void CommandsDesk::retryFailed() { if (mayRetry() && m_core->operatorOrSay()) m_core->pushAgain()->retryFailed(m_chosen); }

void CommandsDesk::askToRollBack()
{
    if (!mayRollBack()) return;
    const PushTarget t = m_core->targetOf(m_chosen);
    m_core->openPush(fleet::CommandAction::Rollback, command().value(u"product").toString(), {}, nullptr, {}, &t);
}

// ---- waiting for a second person ----------------------------------------------------------------------------------

const fleet::CommandReview *CommandsDesk::pendingOne() const
{
    for (const fleet::CommandReview &r : m_core->pending()->waiting())
        if (r.command().id == m_chosenWaiting.toStdString()) return &r;
    return nullptr;
}

void CommandsDesk::refreshWaiting()
{
    const base::TimePoint now = base::Time::now();
    QList<QVariantMap> rows;
    for (const fleet::CommandReview &r : m_core->pending()->waiting()) {
        const std::string why = r.problem(now);
        rows << QVariantMap{{"key", QString::fromStdString(r.command().id)}, {"text", SignerText::describe(r.command())},
                            {"line", why.empty() ? tr("Signed first by %1").arg(QString::fromStdString(r.firstText())) : QString::fromStdString(why)}, {"tone", int(why.empty() ? Tone::Neutral : Tone::Danger)}};
    }
    m_waiting.put(rows);
    if (m_waiting.rowOf(m_chosenWaiting) < 0) m_chosenWaiting = rows.isEmpty() ? QString() : rows.first().value(QStringLiteral("key")).toString();
    if (const auto *one = pendingOne()) ReviewDesk::facts(*one, &m_waitingFacts, false);
    else m_waitingFacts.put({});
    emit changed();
}

void CommandsDesk::chooseWaiting(const QString &id)
{
    m_chosenWaiting = id;
    refreshWaiting();
}

QString CommandsDesk::waitingTitle() const { const auto *r = pendingOne(); return r ? SignerText::describe(r->command()) : QString(); }

QString CommandsDesk::waitingLine() const
{
    const int row = m_waiting.rowOf(m_chosenWaiting);
    return row < 0 ? QString() : m_waiting.rows()[row].value(QStringLiteral("line")).toString();
}

int CommandsDesk::waitingTone() const
{
    const int row = m_waiting.rowOf(m_chosenWaiting);
    return row < 0 ? int(Tone::Neutral) : m_waiting.rows()[row].value(QStringLiteral("tone")).toInt();
}

QString CommandsDesk::waitingNote() const
{
    QStringList out;
    if (m_waiting.count() > 0 && !m_core->pending()->trust().file()) out << tr("Without the fleet's root certificate nobody can say who signed first.");
    if (const int n = m_core->pending()->unreadable()) out << tr("%1 more can't be read by this version.").arg(n);
    return out.join(u' ');
}

void CommandsDesk::review() { if (!m_chosenWaiting.isEmpty()) m_core->pending()->review(m_chosenWaiting); }

} // namespace updraft::fleet_ui
