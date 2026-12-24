#include "updraft/fleet_ui/JoiningDesk.h"

#include <algorithm>

namespace updraft::fleet_ui {

using ui_style::Tone;
using Machine = JoinDesk::Machine;

namespace {
QString q(const std::string &s) { return QString::fromStdString(s); }
constexpr int kPrint = 64;   // characters of a fingerprint
}

JoiningDesk::JoiningDesk(ConsoleCore *core, QObject *parent)
    : QObject(parent), m_core(core), m_form(core->joinDesk()), m_list({"group", "text", "line", "end", "tone"}), m_live(core->client())
{
    connect(desk(), &JoinDesk::changed, this, &JoiningDesk::refresh);
    connect(desk(), &JoinDesk::said, core, &ConsoleCore::showNotice);
    connect(core->session(), &SessionController::changed, this, &JoiningDesk::askServer);
    connect(core->session(), &SessionController::changed, this, &JoiningDesk::changed);
    connect(core->client(), &QtFleetClient::connectionChanged, this, [this](bool ok) { if (ok) askServer(); emit changed(); });
    m_live.setTopics({QStringLiteral("machines")});
    m_live.setInterval(15000);
    connect(&m_live, &LiveTimer::timeout, this, &JoiningDesk::askServer);
}

QString JoiningDesk::why(const char *role) const
{
    const RoleGate *gate = m_core->session()->gate();
    return gate->may(role) ? QString() : gate->why(role);
}

void JoiningDesk::askServer()
{
    if (m_core->client()->connected() && why("operator").isEmpty()) desk()->poll();
}

void JoiningDesk::setShown(bool shown)
{
    if (shown == m_live.isActive()) return;
    if (!shown) return m_live.stop();
    m_live.start();
    askServer();
}

void JoiningDesk::empty()
{
    m_form.close();
    closeAsked();
    m_chosen.clear();
    m_search.clear();
    desk()->empty();
}

// ---- the list

int JoiningDesk::groupOf(const Machine &m) const
{
    if (desk()->wrong(m)) return 0;
    if (desk()->waits(m)) return 1;
    return m.access == "open" ? 2 : 3;
}

QVariantMap JoiningDesk::rowOf(const Machine &m) const
{
    static const QStringList groups{tr("Something is wrong"), tr("Waiting for a person"), tr("Vouched for"), tr("Shut out")};
    const bool other = !m.asked.empty() && m.access != "copied";
    return {{"key", QStringLiteral("machine:") + q(m.machine)}, {"group", groups[groupOf(m)]}, {"text", desk()->nameOf(q(m.machine))}, {"line", other ? tr("Another key asked to join") : desk()->standing(m)},
            {"end", JoinDesk::day(m.enrolled)}, {"tone", int(other ? Tone::Danger : desk()->tone(m))}};
}

QString JoiningDesk::codeName(const QJsonObject &c)
{
    const QString label = c.value(u"label").toString();
    return (label.isEmpty() ? c.value(u"hash").toString().left(12) : label) + (c.value(u"old").toBool() ? tr(" (old system)") : QString());
}

QVariantMap JoiningDesk::rowOf(const QJsonObject &c) const
{
    return {{"key", QStringLiteral("code:") + c.value(u"hash").toString()}, {"group", tr("Codes")}, {"text", codeName(c)}, {"line", tr("Used %1 of %2").arg(c.value(u"used").toInt()).arg(c.value(u"uses").toInt())},
            {"end", tr("until %1").arg(JoinDesk::day(c.value(u"until").toString().toStdString()))}, {"tone", int(Tone::Neutral)}};
}

void JoiningDesk::refresh()
{
    QList<QVariantMap> rows;
    std::vector<const Machine *> machines;
    for (const Machine &m : desk()->machines()) machines.push_back(&m);
    std::stable_sort(machines.begin(), machines.end(), [this](const Machine *a, const Machine *b) { return groupOf(*a) < groupOf(*b); });
    for (const Machine *m : machines) rows << rowOf(*m);
    for (const QJsonValue &c : desk()->codes()) if (!c.toObject().value(u"ended").toBool()) rows << rowOf(c.toObject());
    m_any = !rows.isEmpty();
    const QString wanted = m_search.trimmed();
    rows.removeIf([&](const QVariantMap &r) { return !(r["text"].toString() + u' ' + r["line"].toString() + u' ' + r["key"].toString()).contains(wanted, Qt::CaseInsensitive); });
    m_list.put(rows);
    if (m_list.rowOf(m_chosen) < 0) m_chosen = rows.isEmpty() ? QString() : rows.first().value("key").toString();
    const Machine *m = m_asked.isEmpty() ? nullptr : desk()->find(m_asked);
    if (!m || !desk()->canVouch(*m)) closeAsked();                                // somebody else was quicker, or it was shut out
    emit changed();
}

void JoiningDesk::choose(const QString &key)
{
    if (key == m_chosen || m_list.rowOf(key) < 0) return;
    m_chosen = key;
    emit changed();
}

void JoiningDesk::setSearch(const QString &search)
{
    if (search == m_search) return;
    m_search = search;
    refresh();
}

int JoiningDesk::state() const
{
    if (!why("operator").isEmpty()) return NotAllowed;
    if (m_list.count() > 0) return Shown;
    if (m_any) return NoMatch;
    if (desk()->known()) return Empty;
    return desk()->problem().isEmpty() ? Loading : Failed;
}

QString JoiningDesk::title() const
{
    static const QHash<int, QString> titles{{Loading, tr("Loading")}, {Failed, tr("This can't be loaded")}, {Empty, tr("Nothing has joined yet")}, {NoMatch, tr("Nothing fits")}, {NotAllowed, tr("Not for your role")}};
    return titles.value(state());
}

QString JoiningDesk::words() const
{
    if (state() == NotAllowed) return why("operator");
    return state() == Failed ? desk()->problem() : state() == Empty ? tr("Make a code, and give it to a machine.") : QString();
}

// ---- the chosen one

QJsonObject JoiningDesk::code() const
{
    if (!m_chosen.startsWith(u"code:")) return {};
    for (const QJsonValue &c : desk()->codes()) if (c.toObject().value(u"hash").toString() == id()) return c.toObject();
    return {};
}

QString JoiningDesk::name() const { return machine() ? desk()->nameOf(id()) : code().isEmpty() ? QString() : codeName(code()); }

QVariantList JoiningDesk::warnings() const
{
    QVariantList out;
    const Machine *m = machine();
    const auto say = [&](const QString &text, Tone tone) { if (!text.isEmpty()) out << QVariantMap{{"text", text}, {"tone", int(tone)}}; };
    if (!m) return out;
    say(JoinDesk::otherKey(*m), Tone::Danger);
    say(q(m->note), Tone::Warning);
    return out;
}

QVariantList JoiningDesk::facts() const
{
    QVariantList out;
    const auto fact = [&](const QString &name, const QString &value) { if (!value.isEmpty()) out << QVariantMap{{"name", name}, {"value", value}}; };
    if (const Machine *m = machine()) {
        fact(tr("Joined"), JoinDesk::day(m->enrolled));
        fact(tr("Machine"), id());
        return out;
    }
    const QJsonObject c = code();
    if (c.isEmpty()) return out;
    fact(tr("Used"), tr("%1 of %2").arg(c.value(u"used").toInt()).arg(c.value(u"uses").toInt()));
    fact(tr("Until"), JoinDesk::day(c.value(u"until").toString().toStdString()));
    fact(tr("Made by"), c.value(u"who").toString());
    const QString only = c.value(u"machine").toString();
    fact(tr("Only for"), only.isEmpty() ? QString() : desk()->nameOf(only));
    return out;
}

QString JoiningDesk::whyNotShut() const
{
    if (!machine()) return {};
    return machine()->access == "copied" ? tr("Two machines have this key. Let it join again.") : why("admin");
}

QString JoiningDesk::whyNotAgain() const { return !machine() ? QString() : machine()->access == "again" ? tr("It may already.") : why("admin"); }

// ---- vouching. A machine that joined with this person's code is surely the one they meant. Any other key is compared first.

QString JoiningDesk::askedPrint() const
{
    const Machine *m = m_asked.isEmpty() ? nullptr : desk()->find(m_asked);
    return m ? JoinDesk::fingerprint(*m) : QString();
}

void JoiningDesk::setGiven(const QString &given)
{
    if (given == m_given) return;
    m_given = given;
    emit changed();
}

QString JoiningDesk::givenProblem() const
{
    const QString text = m_given.trimmed();
    const bool hex = std::all_of(text.begin(), text.end(), [](QChar c) { return (c >= u'0' && c <= u'9') || (c >= u'a' && c <= u'f'); });
    if (!hex || text.size() > kPrint) return tr("A fingerprint has %1 characters, 0 to 9 and a to f.").arg(kPrint);
    return text.size() == kPrint && !same() ? JoinDesk::notItsKey() : QString();
}

bool JoiningDesk::same() const
{
    const Machine *m = m_asked.isEmpty() ? nullptr : desk()->find(m_asked);
    return m && JoinDesk::isItsKey(*m, m_given);
}

void JoiningDesk::vouch()
{
    if (!canVouch() || !whyNot().isEmpty()) return;
    if (!compares()) return desk()->vouch({id()});
    m_asked = id();
    m_given.clear();
    emit changed();
    emit vouchWanted();
}

// The key is looked at again now: it may have changed while the question was open.
void JoiningDesk::vouchAsked()
{
    if (!same() || !why("operator").isEmpty()) return;
    const QString id = m_asked;
    closeAsked();
    desk()->vouch({id});
}

void JoiningDesk::closeAsked()
{
    if (m_asked.isEmpty()) return;
    m_asked.clear();
    m_given.clear();
    emit changed();
    emit vouchDone();
}

void JoiningDesk::vouchAll()
{
    if (fitting() > 0 && why("operator").isEmpty()) desk()->vouch(desk()->fitting());
}

// ---- letting in and shutting out

void JoiningDesk::shut()
{
    if (!machine() || !whyNotShut().isEmpty()) return;
    if (shutOut()) return desk()->setAccess({id()}, QStringLiteral("open"));
    if (m_ask) m_ask({tr("Shut out %1?").arg(name()), tr("It can't report or get anything from the fleet server until you let it in. What is installed there stays."), tr("Shut out")},
                     [this, id = id()] { desk()->setAccess({id}, QStringLiteral("shut")); });
}

void JoiningDesk::again()
{
    if (!machine() || !whyNotAgain().isEmpty() || !m_ask) return;
    m_ask({tr("Let %1 join again?").arg(name()), tr("Its key stops counting now. It needs a new code, and has to be vouched for again."), tr("Let join again")},
          [this, id = id()] { desk()->setAccess({id}, QStringLiteral("again")); });
}

void JoiningDesk::removeCode()
{
    if (code().isEmpty() || !whyNot().isEmpty() || !m_ask) return;
    m_ask({tr("Remove the code “%1”?").arg(name()), tr("No more machines can join with it. Those that did stay."), tr("Remove")}, [this, hash = id()] { desk()->removeCode(hash); });
}

} // namespace updraft::fleet_ui
