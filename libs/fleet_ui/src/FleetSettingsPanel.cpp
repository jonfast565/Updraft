#include "updraft/fleet_ui/FleetSettingsPanel.h"

#include "updraft/fleet_ui/DialogParts.h"
#include "updraft/fleet_ui/SettingEditor.h"
#include "updraft/fleet_ui/SettingName.h"
#include "updraft/ui_style/InfoBubble.h"

#include <QHeaderView>
#include <QMenu>
#include <QPointer>
#include <QSignalBlocker>
#include <QSplitter>
#include <QVBoxLayout>

#include <algorithm>
#include <map>

namespace updraft::fleet_ui {

using base::Json;
using ui_style::InfoBubble;
using ui_style::Tone;
using P = DialogParts;

namespace {
constexpr int kPath = Qt::UserRole, kScope = Qt::UserRole, kName = Qt::UserRole + 1;
QString q(const std::string &s) { return QString::fromStdString(s); }
}

SignSettingsDialog::SignSettingsDialog(const FleetSettings::Waiting &all, QWidget *parent)
    : QDialog(parent), m_lines(new QListWidget), m_sign(P::button(QStringLiteral("Sign"), true))
{
    setWindowTitle(QStringLiteral("Sign settings"));
    m_lines->setAccessibleName(QStringLiteral("What you would sign"));
    m_lines->setSelectionMode(QAbstractItemView::NoSelection);
    m_lines->setWordWrap(true);
    for (const std::string &line : keys::MachineDesk::describe(all)) m_lines->addItem(q(line));
    auto *cancel = P::button(QStringLiteral("Cancel"));
    auto *l = new QVBoxLayout(this);
    l->addWidget(P::text(QStringLiteral("These can make a machine run a program or get software from somewhere else. Sign only what you know.")));
    l->addWidget(m_lines);
    l->addLayout(P::right({cancel, m_sign}));
    resize(560, 360);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(m_sign, &QPushButton::clicked, this, &QDialog::accept);
}

FleetSettingsPanel::FleetSettingsPanel(FleetSettings *desk, std::function<QString(const QString &)> nameOf, QWidget *parent)
    : QWidget(parent), m_desk(desk), m_nameOf(std::move(nameOf)), m_layers(new QListWidget), m_table(new QTreeWidget), m_search(P::field(QStringLiteral("Search settings"))), m_onlySet(new QCheckBox(QStringLiteral("Only set"))),
      m_change(P::button(QStringLiteral("Change…"), true)), m_clear(P::button(QStringLiteral("Clear"))), m_add(P::button(QStringLiteral("Add"))), m_up(P::button(QStringLiteral("Up"))), m_down(P::button(QStringLiteral("Down"))),
      m_sign(P::button({})), m_result(P::callout()), m_state(P::text({}, true))
{
    askValue = [this](const SettingsSchema::Entry &e, const Json &now, const QString &where) -> std::optional<Json> {
        SettingDialog d(e, now, where, window());
        QString why;
        return d.exec() == QDialog::Accepted ? d.value(&why) : std::nullopt;
    };
    askSign = [this](const FleetSettings::Waiting &all) { return SignSettingsDialog(all, window()).exec() == QDialog::Accepted; };
    m_layers->setAccessibleName(QStringLiteral("For whom"));
    m_result->setAccessibleName(QStringLiteral("What happened"));
    m_state->setAccessibleName(QStringLiteral("State on this machine"));
    m_up->setAccessibleName(QStringLiteral("Move the group up: later ones win"));
    m_down->setAccessibleName(QStringLiteral("Move the group down: later ones win"));
    m_add->setAccessibleName(QStringLiteral("Add a category, a group or a machine"));
    m_add->setMenu(new QMenu(m_add));
    m_table->setAccessibleName(QStringLiteral("Settings"));
    m_table->setColumnCount(ColCount);
    m_table->setHeaderLabels({QStringLiteral("Setting"), QStringLiteral("Value"), QStringLiteral("On the machine"), QStringLiteral("Signed by")});
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->header()->setStretchLastSection(false);
    m_table->header()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_table->header()->setSectionResizeMode(Here, QHeaderView::Stretch);

    auto *left = new QWidget;
    auto *ll = new QVBoxLayout(left);
    ll->setContentsMargins(0, 0, 0, 0);
    ll->addLayout(InfoBubble::beside(P::text(QStringLiteral("For whom")), QStringLiteral("layers"), QStringLiteral("What is set for a category wins over what is set for all machines, a group over a category, a later group over an earlier one, and a single machine over all of them. "
        "What nobody set here is up to the machine's own file. A machine's owner can lock settings there; those stay as they are.")));
    ll->addWidget(m_layers, 1);
    auto *order = new QHBoxLayout;
    for (QPushButton *b : {m_add, m_up, m_down}) order->addWidget(b);
    order->addStretch(1);
    ll->addLayout(order);
    auto *right = new QWidget;
    auto *rl = new QVBoxLayout(right);
    rl->setContentsMargins(0, 0, 0, 0);
    auto *top = new QHBoxLayout;
    top->addWidget(m_search, 1);
    top->addWidget(m_onlySet);
    rl->addLayout(top);
    rl->addWidget(m_table, 1);
    auto *actions = new QHBoxLayout;
    actions->addWidget(m_state, 1);
    actions->addWidget(m_clear);
    actions->addWidget(m_change);
    rl->addLayout(actions);
    auto *split = new QSplitter;
    split->addWidget(left);
    split->addWidget(right);
    split->setStretchFactor(1, 1);
    split->setChildrenCollapsible(false);
    split->setSizes({220, 700});
    auto *l = new QVBoxLayout(this);
    l->setContentsMargins(0, 8, 0, 0);
    l->setSpacing(8);
    l->addWidget(m_result);
    l->addLayout(P::right({m_sign}));
    l->addWidget(split, 1);

    connect(m_desk, &FleetSettings::changed, this, [this] {
        refresh();
        if (m_place.scope == u"machine") m_desk->loadMachine(m_place.name);
    });
    connect(m_desk, &FleetSettings::said, this, [this](const QString &text, Tone tone) { P::say(m_result, text, tone); });
    connect(m_desk, &FleetSettings::machineLoaded, this, [this](const QString &id) { if (m_place == Place{QStringLiteral("machine"), id}) showTable(); });
    connect(m_layers, &QListWidget::currentItemChanged, this, [this](QListWidgetItem *i) { if (i) open({i->data(kScope).toString(), i->data(kName).toString()}); });
    connect(m_table, &QTreeWidget::itemSelectionChanged, this, &FleetSettingsPanel::selectionChanged);
    connect(m_table, &QTreeWidget::itemDoubleClicked, this, [this] { if (m_change->isEnabled()) change(); });
    connect(m_search, &QLineEdit::textChanged, this, &FleetSettingsPanel::filter);
    connect(m_onlySet, &QCheckBox::toggled, this, &FleetSettingsPanel::filter);
    connect(m_change, &QPushButton::clicked, this, &FleetSettingsPanel::change);
    connect(m_clear, &QPushButton::clicked, this, &FleetSettingsPanel::clearValue);
    connect(m_up, &QPushButton::clicked, this, [this] { move(-1); });
    connect(m_down, &QPushButton::clicked, this, [this] { move(1); });
    connect(m_sign, &QPushButton::clicked, this, &FleetSettingsPanel::sign);
    connect(m_add->menu(), &QMenu::aboutToShow, this, &FleetSettingsPanel::fillAdd);
    refresh();
}

void FleetSettingsPanel::showEvent(QShowEvent *e)
{
    QWidget::showEvent(e);
    m_desk->load();
}

QString FleetSettingsPanel::placeName(const Place &p) const
{
    if (p.scope == u"fleet") return QStringLiteral("All machines");
    if (p.scope == u"category") {
        const auto it = std::find_if(m_values.begin(), m_values.end(), [&](const Named &v) { return v.name == p.name; });
        return it == m_values.end() ? p.name : it->text;
    }
    return p.scope == u"group" ? QStringLiteral("Group %1").arg(p.name) : m_nameOf(p.name);
}

void FleetSettingsPanel::offer(const QStringList &groups, const QStringList &machines, const QList<Named> &values)
{
    m_groups = groups;
    m_machines = machines;
    m_values = values;
    showLayers();
}

void FleetSettingsPanel::fillAdd()
{
    QMenu *menu = m_add->menu();
    menu->clear();
    const auto part = [&](const QString &title, const QString &scope, const QStringList &names) {
        QMenu *sub = menu->addMenu(title);
        for (const QString &n : names) connect(sub->addAction(scope == u"group" ? n : placeName({scope, n})), &QAction::triggered, this, [this, scope, n] { open({scope, n}); });
        sub->setEnabled(!names.isEmpty());
    };
    QStringList values;
    for (const Named &v : m_values) values << v.name;
    part(QStringLiteral("Category"), QStringLiteral("category"), values);
    part(QStringLiteral("Group"), QStringLiteral("group"), m_groups);
    part(QStringLiteral("Machine"), QStringLiteral("machine"), m_machines);
}

void FleetSettingsPanel::open(const Place &p)
{
    if (p == m_place && m_table->topLevelItemCount() > 0) return;
    m_place = p;
    if (p.scope == u"machine") m_desk->loadMachine(p.name);
    refresh();
}

void FleetSettingsPanel::refresh()
{
    showLayers();
    showTable();
    const int waits = m_desk->waitingCount();
    m_sign->setVisible(waits > 0);
    m_sign->setText(waits == 1 ? QStringLiteral("Sign for 1 machine…") : QStringLiteral("Sign for %1 machines…").arg(waits));
}

// The layers in the order they apply, and the one being looked at even when it says nothing yet.
void FleetSettingsPanel::showLayers()
{
    const QSignalBlocker quiet(m_layers);
    m_layers->clear();
    std::vector<Place> all{{}};
    for (const char *scope : {"category", "group", "machine"}) {
        for (const auto &l : m_desk->layers()) if (l.place.scope == QLatin1String(scope)) all.push_back(l.place);
        if (m_place.scope == QLatin1String(scope) && std::find(all.begin(), all.end(), m_place) == all.end()) all.push_back(m_place);
    }
    for (const Place &p : all) {
        auto *i = new QListWidgetItem(placeName(p), m_layers);
        i->setData(kScope, p.scope);
        i->setData(kName, p.name);
        i->setToolTip(p.name);
        if (p == m_place) m_layers->setCurrentItem(i);
    }
    const int at = int(m_desk->groups().indexOf(m_place.name));
    const bool group = m_place.scope == u"group" && at >= 0;
    m_up->setEnabled(group && at > 0);
    m_down->setEnabled(group && at + 1 < m_desk->groups().size());
}

void FleetSettingsPanel::showTable()
{
    const auto *kept = selected();
    const bool machine = m_place.scope == u"machine";
    const Json here = m_desk->settingsOf(m_place);
    const Json &there = m_desk->machine();
    {
        const QSignalBlocker quiet(m_table);
        m_table->clear();
        std::map<QString, QTreeWidgetItem *> sections;
        QFont bold = m_table->font();
        bold.setBold(true);
        for (const auto &e : SettingsSchema::entries()) {
            if (e.part == SettingsSchema::Part::Software) continue;               // assigned on the Software page
            const auto words = SettingName::of(e.path);
            QTreeWidgetItem *&section = sections[words.section];
            if (!section) {
                section = new QTreeWidgetItem(m_table, {words.section});
                section->setFont(Name, bold);
                section->setFlags(Qt::ItemIsEnabled);
            }
            const QString path = QString::fromLatin1(e.path);
            const Json &effect = there["settings"][e.path];
            const QString from = q(effect["from"].asString()), value = SettingName::value(e, effect["value"]), note = machine ? FleetSettings::noteFor(there, path) : QString();
            QString far = !machine || value.isEmpty() ? QString() : from == u"machine" ? value : QStringLiteral("%1 (%2)").arg(value, from == u"fleet" ? QStringLiteral("all machines") : from.startsWith(u"category ") ? placeName({QStringLiteral("category"), from.mid(9)}) : from);
            if (!note.isEmpty() && (effect.isObject() || note == u"Locked there")) far = note;
            auto *i = new QTreeWidgetItem(section, {words.name, SettingName::value(e, SettingsSchema::at(here, e.path)), far, e.part == SettingsSchema::Part::Everyday ? QStringLiteral("Server") : QStringLiteral("Person")});
            i->setData(Name, kPath, path);
            i->setToolTip(Name, path);
            i->setToolTip(Here, i->text(Here));
            if (kept == &e) i->setSelected(true);
        }
        m_table->expandAll();
        m_table->setColumnHidden(There, !machine);
    }
    m_state->setText(machine && there.isObject() ? FleetSettings::stateOf(there) : QString());
    filter();
    selectionChanged();
}

void FleetSettingsPanel::filter()
{
    const QString wanted = m_search->text().trimmed();
    for (int s = 0; s < m_table->topLevelItemCount(); ++s) {
        QTreeWidgetItem *section = m_table->topLevelItem(s);
        int left = 0;
        for (int r = 0; r < section->childCount(); ++r) {
            QTreeWidgetItem *i = section->child(r);
            const bool said = (section->text(Name) + u' ' + i->text(Name) + u' ' + i->data(Name, kPath).toString()).contains(wanted, Qt::CaseInsensitive);
            const bool set = !i->text(Here).isEmpty() || !i->text(There).isEmpty();
            i->setHidden(!said || (m_onlySet->isChecked() && !set));
            left += !i->isHidden();
        }
        section->setHidden(left == 0);
    }
}

QTreeWidgetItem *FleetSettingsPanel::row(const QString &path) const
{
    for (int s = 0; s < m_table->topLevelItemCount(); ++s)
        for (int r = 0; r < m_table->topLevelItem(s)->childCount(); ++r)
            if (QTreeWidgetItem *i = m_table->topLevelItem(s)->child(r); i->data(Name, kPath).toString() == path) return i;
    return nullptr;
}

const SettingsSchema::Entry *FleetSettingsPanel::selected() const
{
    const auto items = m_table->selectedItems();
    return items.isEmpty() ? nullptr : SettingsSchema::find(items.first()->data(Name, kPath).toString().toStdString());
}

void FleetSettingsPanel::selectionChanged()
{
    const auto *e = selected();
    m_change->setEnabled(e && std::string_view(e->path) != "categories");   // those are set on the machines themselves
    m_clear->setEnabled(e && !SettingsSchema::at(m_desk->settingsOf(m_place), e->path).isNull());
}

void FleetSettingsPanel::change()
{
    const auto *e = selected();
    const Place place = m_place;
    if (!e) return;
    if (const auto v = askValue(*e, SettingsSchema::at(m_desk->settingsOf(place), e->path), placeName(place))) m_desk->set(place, QString::fromLatin1(e->path), *v);
}

void FleetSettingsPanel::clearValue()
{
    if (const auto *e = selected()) m_desk->set(m_place, QString::fromLatin1(e->path), Json());
}

void FleetSettingsPanel::move(int by)
{
    QStringList groups = m_desk->groups();
    const int at = int(groups.indexOf(m_place.name)), to = at + by;
    if (at < 0 || to < 0 || to >= groups.size()) return;
    groups.move(at, to);
    m_desk->setOrder(groups);
}

void FleetSettingsPanel::sign()
{
    m_desk->loadWaiting([this, self = QPointer(this)](const FleetSettings::Waiting &all, const QString &why) {
        if (!self) return;
        if (!why.isEmpty()) return P::say(m_result, why, Tone::Danger);
        if (!all.empty() && askSign(all) && self) m_desk->sign(all);
    });
}

} // namespace updraft::fleet_ui
