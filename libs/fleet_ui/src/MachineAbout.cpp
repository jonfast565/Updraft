#include "updraft/fleet_ui/MachineAbout.h"
#include "updraft/fleet/MachineTags.h"
#include "updraft/fleet_ui/MachineAboutDialog.h"
#include "updraft/fleet_ui/MachinesModel.h"

#include <algorithm>

namespace updraft::fleet_ui {

using fleet::MachineTags;

MachineAbout::MachineAbout(ConsoleCore *core, QObject *parent) : QObject(parent), m_core(core), m_rows({"text", "change"}) {}

void MachineAbout::begin(const QStringList &machines)
{
    m_machines = {};
    m_tags.clear();
    for (const QString &id : machines) m_machines << m_core->machineById(id);
    for (const QString &tag : MachineAboutDialog::tagsOf(m_machines)) {
        const int on = int(std::count_if(m_machines.begin(), m_machines.end(), [&](const QJsonValue &m) { return m.toObject().value(u"tags").toArray().contains(tag); }));
        m_tags << Tag{tag, on, Kept};
    }
    put();
    emit asked();
}

void MachineAbout::put()
{
    QList<QVariantMap> rows;
    for (const Tag &t : m_tags) {
        const bool some = several() && t.state != Added && t.on < m_machines.size();
        rows << QVariantMap{{"key", t.name}, {"text", some ? tr("%1 (%2 of %3)").arg(t.name).arg(t.on).arg(m_machines.size()) : t.name}, {"change", t.state}};
    }
    m_rows.put(rows);
    emit changed();
}

QString MachineAbout::title() const
{
    return several() ? tr("Tags of %1 machines").arg(m_machines.size()) : tr("Tags and note of %1").arg(MachinesModel::displayName(m_machines[0].toObject()));
}

QStringList MachineAbout::of(State s) const
{
    QStringList out;
    for (const Tag &t : m_tags) if (t.state == s) out << t.name;
    return out;
}

QStringList MachineAbout::suggestions(const QString &typed) const
{
    QStringList out;
    const QString start = typed.trimmed().toLower();
    for (const QString &t : MachineAboutDialog::tagsOf(m_core->client()->machines()))
        if (t.startsWith(start) && std::none_of(m_tags.begin(), m_tags.end(), [&](const Tag &had) { return had.name == t; })) out << t;
    return out.mid(0, 6);
}

QString MachineAbout::tagProblem(const QString &typed) const
{
    if (typed.trimmed().isEmpty()) return {};
    if (!MachineTags::valid(MachineTags::tidy(typed.toStdString()))) return tr("At most 40 lower-case letters, digits, “.”, “_” or “-”.");
    const auto kept = m_tags.size() - of(Removed).size();
    return kept >= qsizetype(MachineTags::kMaxTags) ? tr("At most %1 tags.").arg(MachineTags::kMaxTags) : QString();
}

bool MachineAbout::add(const QString &typed)
{
    if (typed.trimmed().isEmpty() || !tagProblem(typed).isEmpty()) return false;
    const QString tag = QString::fromStdString(MachineTags::tidy(typed.toStdString()));
    const auto had = std::find_if(m_tags.begin(), m_tags.end(), [&](const Tag &t) { return t.name == tag; });
    if (had == m_tags.end()) m_tags << Tag{tag, 0, Added};
    else had->state = had->on == m_machines.size() ? Kept : Added;   // on some of them: now on all
    put();
    return true;
}

void MachineAbout::flip(const QString &tag)
{
    const auto t = std::find_if(m_tags.begin(), m_tags.end(), [&](const Tag &x) { return x.name == tag; });
    if (t == m_tags.end()) return;
    if (t->state == Added && t->on == 0) m_tags.erase(t);
    else t->state = t->state == Kept ? Removed : Kept;
    put();
}

QString MachineAbout::noteProblem(const QString &note) const
{
    return MachineTags::validNote(note.toStdString()) ? QString() : tr("At most %1 characters.").arg(MachineTags::kMaxNoteChars);
}

void MachineAbout::save(const QString &note)
{
    if (m_machines.isEmpty() || !m_core->operatorOrSay()) return;
    const auto list = [this](State s) { return QJsonArray::fromStringList(of(s)); };
    if (!several()) {
        if (!noteProblem(note).isEmpty()) return;
        return m_core->send("PUT", QStringLiteral("/admin/machines/%1/about").arg(m_machines[0].toObject().value(u"id").toString()),
                            {{"tags", QJsonArray::fromStringList(of(Kept) + of(Added))}, {"note", note.trimmed()}}, tr("Saved."));
    }
    if (!different()) return;
    QJsonArray ids;
    for (const QJsonValue &m : m_machines) ids << m.toObject().value(u"id");
    m_core->send("POST", QStringLiteral("/admin/tags"), {{"machines", ids}, {"add", list(Added)}, {"remove", list(Removed)}}, tr("Saved."));
}

} // namespace updraft::fleet_ui
