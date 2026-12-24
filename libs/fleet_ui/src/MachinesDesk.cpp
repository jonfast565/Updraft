#include "updraft/fleet_ui/MachinesDesk.h"
#include "updraft/fleet/RuleCompletion.h"
#include "updraft/fleet/RuleLanguage.h"
#include "updraft/fleet_ui/MachineAboutDialog.h"
#include "updraft/fleet_ui/PushPlanner.h"
#include "updraft/qt_convert/QtJson.h"
#include "updraft/qt_convert/QtText.h"
#include "updraft/results/FleetCsv.h"

#include <QFileDialog>

#include <algorithm>

namespace updraft::fleet_ui {

MachinesDesk::MachinesDesk(ConsoleCore *core, QObject *parent) : QObject(parent), m_core(core), m_list(&m_machines), m_detail(core), m_about(core)
{
    m_askPath = [] { return QFileDialog::getSaveFileName(nullptr, tr("Export (readable only by you)"), QStringLiteral("machines.csv"), QStringLiteral("CSV (*.csv)")); };
    m_typing.setSingleShot(true);
    m_typing.setInterval(400);
    connect(&m_typing, &QTimer::timeout, this, &MachinesDesk::judge);
    connect(core->client(), &QtFleetClient::machinesChanged, this, &MachinesDesk::refresh);
    connect(core->client(), &QtFleetClient::connectionChanged, this, &MachinesDesk::changed);
    connect(core, &ConsoleCore::machinesTouched, this, [this] { if (!m_detail.machine().isEmpty()) m_detail.ask(); });
    connect(core->session(), &SessionController::changed, this, &MachinesDesk::changed);
    connect(core->session(), &SessionController::changed, this, &MachinesDesk::chosenChanged);
    connect(&m_list, &MachineList::chosenChanged, this, &MachinesDesk::follow);
    connect(&m_list, &MachineList::countChanged, this, &MachinesDesk::changed);
    core->setSelectedMachines([this] { return m_list.chosen(); });
}

void MachinesDesk::refresh()
{
    m_got = true;
    m_machines.update(m_core->client()->machines());
    follow();
    if (!m_where.isEmpty()) judge();
    emit changed();
}

void MachinesDesk::empty()
{
    m_got = false;
    m_machines.update({});
    emit changed();
}

// One machine chosen: its details. Several, or none: nobody's.
void MachinesDesk::follow()
{
    const QStringList ids = m_list.chosen();
    m_detail.show(ids.size() == 1 ? machine(ids.first()) : QJsonObject());
    emit chosenChanged();
}

int MachinesDesk::state() const
{
    if (m_machines.rowCount() > 0) return m_list.count() > 0 ? Shown : m_searching ? Searching : NoMatch;
    if (!m_core->client()->configured() || m_core->session()->ended()) return SignedOut;
    if (!problem().isEmpty()) return Failed;
    return m_got ? Empty : Loading;
}

// ---- which are shown ----

void MachinesDesk::setSearch(const QString &s)
{
    if (s == m_search) return;
    m_search = s;
    m_list.setText(s);
    emit filtered();
}

void MachinesDesk::setStatus(const QString &s)
{
    if (s == m_status) return;
    m_status = s;
    m_list.setAttention(s == QLatin1String(kAttention));
    m_list.setPresence(s == QLatin1String(kAttention) ? QString() : s);
    emit filtered();
}

void MachinesDesk::setGroup(const QString &g)
{
    if (g == m_group) return;
    m_group = g;
    m_list.setGroup(g);
    emit filtered();
}

void MachinesDesk::setTag(const QString &t)
{
    if (t == m_tag) return;
    m_tag = t;
    m_list.setTag(t);
    emit filtered();
}

QStringList MachinesDesk::groups() const { return PushPlanner::groups(m_core->client()->machines()); }
QStringList MachinesDesk::tags() const { return MachineAboutDialog::tagsOf(m_core->client()->machines()); }

QVariantList MachinesDesk::filters() const
{
    QVariantList out;
    const auto on = [&](const char *key, const QString &text) { out << QVariantMap{{"key", QLatin1String(key)}, {"text", text}}; };
    if (!m_status.isEmpty()) on("status", m_status == QLatin1String(kAttention) ? tr("Needs attention") : m_status);
    if (!m_group.isEmpty()) on("group", tr("Group: %1").arg(m_group));
    if (!m_tag.isEmpty()) on("tag", tr("Tag: %1").arg(m_tag));
    if (!m_typed.isEmpty()) on("condition", m_typed);
    return out;
}

void MachinesDesk::clearFilter(const QString &key)
{
    if (key == u"status") setStatus({});
    if (key == u"group") setGroup({});
    if (key == u"tag") setTag({});
    if (key == u"condition") find({}, true);
}

void MachinesDesk::clearFilters()
{
    setSearch({});
    for (const char *key : {"status", "group", "tag", "condition"}) clearFilter(QLatin1String(key));
}

void MachinesDesk::find(const QString &condition, bool now)
{
    const QString text = condition.simplified();
    if (text == m_typed) return;
    m_typed = text;
    m_where.clear();
    now ? judge() : m_typing.start();
    emit filtered();
}

void MachinesDesk::setFound(const QString &text, bool wrong)
{
    m_found = text;
    m_wrong = wrong;
    emit filtered();
    emit changed();
}

// The server judges a condition. Until it has answered nothing is listed, so nothing can be chosen that it does not hold for.
void MachinesDesk::judge()
{
    m_typing.stop();
    const bool again = !m_where.isEmpty();
    m_searching = false;
    if (m_typed.isEmpty()) {
        m_list.setMatches(std::nullopt);
        return setFound({}, false);
    }
    if (const auto parsed = fleet::RuleLanguage::parseCondition(m_typed.toStdString()); !parsed.ok()) {
        m_list.setMatches(QSet<QString>());
        return setFound(QString::fromStdString(parsed.problem()), true);
    }
    m_where = m_typed;
    if (!again) {
        m_searching = true;
        m_list.setMatches(QSet<QString>());
        setFound(tr("Searching"), false);
    }
    m_core->findMachines(m_where, [this, self = QPointer(this), where = m_where](const QString &problem, const QStringList &ids, int undetermined) {
        if (!self || where != m_where) return;   // another one was typed meanwhile
        m_searching = false;
        m_list.setMatches(QSet<QString>(ids.begin(), ids.end()));
        if (!problem.isEmpty()) return setFound(problem, true);
        const QString unknown = undetermined > 0 ? tr(", unknown for %1").arg(undetermined) : QString();
        setFound((ids.size() == 1 ? tr("Holds for 1 machine") : tr("Holds for %1 machines").arg(ids.size())) + unknown, false);
    });
}

QVariantMap MachinesDesk::completions(const QString &before) const
{
    const fleet::Completion c = fleet::RuleCompletion::inCondition(before.toStdString());
    return {{"items", QtText::fromStd(c.items)}, {"prefix", c.prefixLength}};
}

void MachinesDesk::sortBy(int column)
{
    const bool same = column == sortColumn();
    m_list.sort(column, same && !descending() ? Qt::DescendingOrder : Qt::AscendingOrder);
    emit sorted();
}

void MachinesDesk::open(const QString &id)
{
    if (m_list.rowOf(id) < 0) clearFilters();
    m_list.choose(id);
}

void MachinesDesk::showOnly(const QString &status)
{
    clearFilters();
    setStatus(status);
}

// ---- those chosen ----

QStringList MachinesDesk::names(const QStringList &ids) const
{
    QStringList out;
    for (const QString &id : ids) out << MachinesModel::displayName(machine(id));
    return out;
}

QString MachinesDesk::chosenText() const { return chosen() == 1 ? names(m_list.chosen()).first() : tr("%1 machines").arg(chosen()); }

QVariantList MachinesDesk::chosenBy() const
{
    QVariantList out;
    const QStringList ids = m_list.chosen();
    for (const char *presence : {"Online", "Stale", "Offline"}) {
        const auto n = std::count_if(ids.begin(), ids.end(), [&](const QString &id) { return machine(id).value(u"presence").toString() == QLatin1String(presence); });
        if (n > 0) out << QVariantMap{{"status", QLatin1String(presence)}, {"tone", int(MachinesModel::presenceTone(QLatin1String(presence)))}, {"machines", int(n)}};
    }
    return out;
}

QStringList MachinesDesk::sleepers() const
{
    QStringList out;
    for (const QString &id : m_list.chosen()) if (machine(id).value(u"presence").toString() != u"Online") out << id;
    return out;
}

QString MachinesDesk::whyNot() const { return m_core->session()->gate()->may("operator") ? QString() : m_core->session()->gate()->why("operator"); }

QString MachinesDesk::whyNotForget() const
{
    if (const QString why = m_core->whyNotForget(); !why.isEmpty()) return why;
    const QStringList ids = m_list.chosen();
    const bool gone = std::all_of(ids.begin(), ids.end(), [this](const QString &id) { return machine(id).value(u"presence").toString() == u"Offline"; });
    return gone ? QString() : tr("Only for machines that are offline.");
}

void MachinesDesk::send() { if (chosen() > 0 && m_core->operatorOrSay()) m_core->openPush(fleet::CommandAction::Install, {}, m_list.chosen()); }
void MachinesDesk::runScript() { if (chosen() > 0 && m_core->operatorOrSay()) m_core->scriptDesk()->open(m_list.chosen()); }
void MachinesDesk::wake() { if (asleep() > 0) m_core->askHowToWake(sleepers()); }
void MachinesDesk::editAbout() { if (chosen() > 0 && m_core->operatorOrSay()) m_about.begin(m_list.chosen()); }
void MachinesDesk::terminal() { if (!m_detail.machine().isEmpty()) m_core->openTerminal(m_detail.machine(), m_detail.name()); }
void MachinesDesk::desktop() { if (!m_detail.machine().isEmpty()) m_core->openDesktop(m_detail.machine(), m_detail.name()); }

QVariantList MachinesDesk::results() const
{
    QVariantList out;
    for (const auto &s : ResultsDesk::shared(m_core->client()->commands(), m_core->client()->machines(), m_list.chosen())) out << QVariantMap{{"command", s.command}, {"text", s.title}};
    return out;
}

void MachinesDesk::showResults(const QString &command) { m_core->resultsDesk()->open({command}, m_list.chosen()); }

void MachinesDesk::askToForget()
{
    if (chosen() == 0 || !whyNotForget().isEmpty()) return;
    m_forgetting = m_list.chosen();
    const QString all = ConsoleCore::forgetQuestion(names(m_forgetting)), title = tr("Forget %1?").arg(chosenText());
    emit forgetAsked(title, all.startsWith(title) ? all.mid(title.size()).trimmed() : all);
}

void MachinesDesk::forget() { m_core->forget(std::exchange(m_forgetting, {})); }

void MachinesDesk::exportCsv()
{
    QJsonArray shown;
    for (int i = 0; i < m_list.count(); ++i) shown << m_machines.machineAt(m_list.mapToSource(m_list.index(i, 0)).row());
    const std::string csv = results::FleetCsv::machines(QtJson::fromQt(shown));   // as shown when it was asked for
    if (const QString path = m_askPath(); !path.isEmpty()) m_core->saveCsv(path, csv);
}

// ---- as it was left ----

void MachinesDesk::saveView(QSettings &to) const
{
    const std::pair<const char *, QVariant> all[] = {{"sort", sortColumn()}, {"descending", descending()}, {"search", m_search}, {"status", m_status}, {"group", m_group}, {"tag", m_tag}, {"condition", m_typed}};
    for (const auto &[key, value] : all) to.setValue(QStringLiteral("console/machines/") + QLatin1String(key), value);
}

void MachinesDesk::restoreView(const QSettings &from)
{
    const auto was = [&](const char *key) { return from.value(QStringLiteral("console/machines/") + QLatin1String(key)); };
    m_list.sort(std::clamp(was("sort").toInt(), 0, MachinesModel::ColumnCount - 1), was("descending").toBool() ? Qt::DescendingOrder : Qt::AscendingOrder);
    setSearch(was("search").toString());
    setStatus(was("status").toString());
    setGroup(was("group").toString());
    setTag(was("tag").toString());
    m_typed = was("condition").toString();
    if (!m_typed.isEmpty()) judge();
    emit sorted();
}

} // namespace updraft::fleet_ui
