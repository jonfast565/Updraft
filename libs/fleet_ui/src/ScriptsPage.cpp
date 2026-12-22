#include "updraft/fleet_ui/ScriptsPage.h"
#include "updraft/fleet_ui/MachinesModel.h"

#include <QHBoxLayout>
#include <QJsonObject>
#include <QVBoxLayout>

namespace updraft::fleet_ui {

ScriptsPage::ScriptsPage(QWidget *parent)
    : QWidget(parent), m_view(new JobsView), m_machine(new QComboBox), m_summary(new QLabel), m_new(new QPushButton(QStringLiteral("New script…"))),
      m_empty(new EmptyState(ui_style::Glyph::Details, QStringLiteral("No scripts or jobs yet"),
                             QStringLiteral("Scripts, installs and downloads the console sends show here, with what each machine reported."))),
      m_stack(new QStackedLayout)
{
    m_machine->setAccessibleName(QStringLiteral("Show jobs for"));
    m_machine->addItem(QStringLiteral("All machines"), QString());
    m_summary->setProperty("muted", true);
    m_summary->setAccessibleName(QStringLiteral("Job count"));
    auto *header = new QHBoxLayout;
    auto *title = new QLabel(QStringLiteral("Scripts and jobs"));
    QFont f = title->font();
    f.setBold(true);
    f.setPointSizeF(f.pointSizeF() * 1.15);
    title->setFont(f);
    header->addWidget(title);
    header->addWidget(m_machine);
    header->addWidget(m_summary, 1);
    m_new->setAccessibleName(QStringLiteral("Write a script and run it"));
    header->addWidget(m_new);
    connect(m_new, &QPushButton::clicked, this, &ScriptsPage::editorRequested);
    auto *host = new QWidget;
    host->setLayout(m_stack);
    m_stack->addWidget(m_view);
    m_stack->addWidget(m_empty);
    auto *l = new QVBoxLayout(this);
    l->addLayout(header);
    l->addWidget(host, 1);
    connect(m_machine, &QComboBox::currentIndexChanged, this, [this] { emit machineFilterChanged(machine()); });
    connect(m_view->table()->model(), &QAbstractItemModel::rowsInserted, this, [this] { showEmptyOrView(); });
    connect(m_view->table()->model(), &QAbstractItemModel::rowsRemoved, this, [this] { showEmptyOrView(); });
    connect(m_view, &JobsView::keptChanged, this, [this] { showEmptyOrView(); });
    showEmptyOrView();
}

QString ScriptsPage::machine() const { return m_machine->currentData().toString(); }

void ScriptsPage::showEmptyOrView()
{
    const int n = m_view->table()->rowCount();
    m_stack->setCurrentWidget(n == 0 ? static_cast<QWidget *>(m_empty) : m_view);
    QStringList parts{n == 0 ? QString() : QStringLiteral("%1 shown, newest first.").arg(n), m_view->kept()};
    parts.removeAll(QString());
    m_summary->setText(parts.join(QLatin1Char(' ')));
    // with a limit, an empty list does not mean nothing ever ran
    m_empty->setTexts(m_view->kept().isEmpty() ? QStringLiteral("No scripts or jobs yet") : QStringLiteral("No scripts or jobs to show"),
                      QStringLiteral("Scripts, installs and downloads the console sends show here, with what each machine reported."));
}

void ScriptsPage::setMachines(const QJsonArray &machines)
{
    QHash<QString, QString> names;
    const QString keep = machine();
    QSignalBlocker block(m_machine);
    m_machine->clear();
    m_machine->addItem(QStringLiteral("All machines"), QString());
    for (const QJsonValue &v : machines) {
        const QJsonObject m = v.toObject();
        const QString id = m.value(u"id").toString(), name = MachinesModel::displayName(m);
        names.insert(id, name);
        m_machine->addItem(name, id);
    }
    const int at = m_machine->findData(keep);
    m_machine->setCurrentIndex(at < 0 ? 0 : at);
    block.unblock();
    m_view->setMachineNames(names);
    if (machine() != keep) emit machineFilterChanged(machine());   // the machine it showed is gone
}

void ScriptsPage::showMachine(const QString &id)
{
    const int at = m_machine->findData(id);
    m_machine->setCurrentIndex(at < 0 ? 0 : at);
}

} // namespace updraft::fleet_ui
