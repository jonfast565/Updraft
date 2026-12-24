#include "updraft/fleet_ui/MachinePicker.h"
#include "updraft/fleet_ui/MachinesModel.h"

#include <QJsonObject>
#include <QVBoxLayout>

#include <algorithm>

namespace updraft::fleet_ui {

namespace { enum Data { Id = Qt::UserRole, Words, Name }; }

MachinePicker::MachinePicker(const QString &listName, const QString &searchName, QWidget *parent) : QWidget(parent), m_search(new QLineEdit), m_list(new QListWidget)
{
    m_search->setPlaceholderText(QStringLiteral("Search by name, group or platform"));
    m_search->setAccessibleName(searchName);
    m_search->setClearButtonEnabled(true);
    m_list->setAccessibleName(listName);
    auto *l = new QVBoxLayout(this);
    l->setContentsMargins(0, 0, 0, 0);
    l->addWidget(m_search);
    l->addWidget(m_list, 1);
    connect(m_search, &QLineEdit::textChanged, this, &MachinePicker::filter);
    connect(m_list, &QListWidget::itemChanged, this, &MachinePicker::changed);
}

void MachinePicker::setMachines(const QJsonArray &machines)
{
    const QStringList kept = chosen();
    const QSignalBlocker block(m_list);
    m_list->clear();
    for (const QJsonValue &v : machines) {
        const QJsonObject m = v.toObject();
        const QString id = m.value(u"id").toString(), presence = m.value(u"presence").toString(), name = MachinesModel::displayName(m);
        const bool away = presence == u"Offline" || presence == u"NeverSeen";
        auto *it = new QListWidgetItem(away ? name + QStringLiteral(" (offline)") : name, m_list);
        it->setFlags(it->flags() | Qt::ItemIsUserCheckable);
        it->setCheckState(kept.contains(id) ? Qt::Checked : Qt::Unchecked);
        QStringList words{it->text(), m.value(u"platform").toString(), id};
        for (const QJsonValue &g : m.value(u"host_groups").toArray()) words << g.toString();
        it->setData(Id, id);
        it->setData(Words, words.join(u' '));
        it->setData(Name, name);
        it->setToolTip(m.value(u"platform").toString());
    }
    filter();
}

void MachinePicker::choose(const QStringList &ids)
{
    {
        const QSignalBlocker block(m_list);
        for (int i = 0; i < m_list->count(); ++i) m_list->item(i)->setCheckState(ids.contains(m_list->item(i)->data(Id).toString()) ? Qt::Checked : Qt::Unchecked);
    }
    m_search->clear();
    emit changed();
}

QStringList MachinePicker::chosen() const
{
    QStringList out;
    for (int i = 0; i < m_list->count(); ++i) if (m_list->item(i)->checkState() == Qt::Checked) out << m_list->item(i)->data(Id).toString();
    return out;
}

QStringList MachinePicker::names() const
{
    QStringList out;
    for (int i = 0; i < m_list->count(); ++i) if (m_list->item(i)->checkState() == Qt::Checked) out << m_list->item(i)->data(Name).toString();
    return out;
}

void MachinePicker::filter()
{
    const QStringList words = m_search->text().split(u' ', Qt::SkipEmptyParts);
    for (int i = 0; i < m_list->count(); ++i) {
        const QString all = m_list->item(i)->data(Words).toString();
        m_list->item(i)->setHidden(!std::all_of(words.begin(), words.end(), [&](const QString &w) { return all.contains(w, Qt::CaseInsensitive); }));
    }
}

} // namespace updraft::fleet_ui
