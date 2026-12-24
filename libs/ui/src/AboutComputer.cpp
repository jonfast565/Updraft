#include "updraft/ui/AboutComputer.h"

#include "updraft/ui/HistoryView.h"
#include "updraft/ui_style/Metrics.h"

#include <QDialogButtonBox>
#include <QFontDatabase>
#include <QFormLayout>
#include <QLocale>
#include <QVBoxLayout>

namespace updraft::ui {

using ui_style::Metrics;

AboutComputer::AboutComputer(QtAgentClient *agent, QWidget *parent) : QDialog(parent), m_agent(agent)
{
    setWindowTitle(tr("About this computer"));
    auto *form = new QFormLayout;
    for (const auto &[label, name] : std::initializer_list<std::pair<QLabel **, QString>>{
             {&m_machine, tr("Computer")}, {&m_platform, tr("System")}, {&m_policy, tr("Policy")}, {&m_lastCheck, tr("Last check")}, {&m_updates, tr("Updates")}}) {
        *label = new QLabel;
        (*label)->setTextFormat(Qt::PlainText);
        (*label)->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
        (*label)->setAccessibleName(name);
        form->addRow(name + u':', *label);
    }
    m_machine->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    auto *box = new QDialogButtonBox(QDialogButtonBox::Close);
    connect(box, &QDialogButtonBox::rejected, this, &QDialog::reject);
    auto *l = new QVBoxLayout(this);
    l->setContentsMargins(Metrics::Page, Metrics::Page, Metrics::Page, Metrics::Large);
    l->setSpacing(Metrics::Large);
    l->addLayout(form);
    l->addWidget(box);
    connect(m_agent, &QtAgentClient::statusChanged, this, &AboutComputer::refresh);
    refresh();
}

void AboutComputer::refresh()
{
    const QJsonObject s = m_agent->status();
    const auto text = [&s](QStringView key) { return s.value(key).toString(); };
    const QString unknown = tr("Unknown: the agent is not running");
    const QString number = s.contains(u"policySerial") ? QString::number(qint64(s.value(u"policySerial").toDouble())) : tr("None yet");
    const QDateTime until = HistoryView::time(text(u"policyExpires"));
    const bool on = m_agent->connected() && !s.isEmpty();
    m_machine->setText(on ? text(u"machineId") : unknown);
    m_platform->setText(on ? text(u"platform") : unknown);
    m_policy->setText(!on ? unknown : until.isValid() ? tr("%1, valid until %2").arg(number, QLocale().toString(until, QLocale::ShortFormat)) : number);
    m_lastCheck->setText(!on ? unknown : s.contains(u"lastCheck") ? HistoryView::when(HistoryView::time(text(u"lastCheck"))) : tr("Never"));
    m_updates->setText(!on ? unknown : s.value(u"paused").toBool() ? tr("Paused") : s.contains(u"deferred") ? tr("Put off: %1").arg(text(u"deferred")) : tr("On"));
}

} // namespace updraft::ui
