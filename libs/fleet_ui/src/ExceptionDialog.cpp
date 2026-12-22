#include "updraft/fleet_ui/ExceptionDialog.h"
#include "updraft/fleet/RuleException.h"
#include "updraft/fleet_ui/DialogParts.h"
#include "updraft/qt_convert/QtJson.h"
#include "updraft/ui_style/InfoBubble.h"

#include <QDateTime>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QPushButton>
#include <QTimeZone>
#include <QVBoxLayout>

namespace updraft::fleet_ui {

ExceptionDialog::ExceptionDialog(const QString &rule, const QStringList &machines, QWidget *parent)
    : QDialog(parent), m_reason(new QLineEdit), m_until(new QDateEdit), m_problem(DialogParts::callout())
{
    setModal(true);
    setMinimumWidth(440);
    setWindowTitle(QStringLiteral("Exception from “%1”").arg(rule));
    m_problem->setAccessibleName(QStringLiteral("Problem"));
    auto *who = new QLabel(machines.size() == 1 ? machines.first() : QStringLiteral("%1 machines").arg(machines.size()));
    who->setTextFormat(Qt::PlainText);
    who->setToolTip(machines.join(u'\n').toHtmlEscaped());
    m_reason->setAccessibleName(QStringLiteral("Reason"));
    m_reason->setMaxLength(int(fleet::RuleException::kMaxReasonChars));
    const QDate today = QDateTime::currentDateTimeUtc().date();
    m_until->setAccessibleName(QStringLiteral("Last day of the exception"));
    m_until->setCalendarPopup(true);
    m_until->setDisplayFormat(QStringLiteral("yyyy-MM-dd"));
    m_until->setDateRange(today, today.addDays(fleet::RuleException::kMaxDays));
    m_until->setDate(today.addDays(30));
    auto *form = new QFormLayout;
    form->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
    form->addRow(QStringLiteral("For"), who);
    form->addRow(QStringLiteral("Until"), ui_style::InfoBubble::beside(m_until, QStringLiteral("exceptions"),
        QStringLiteral("Its last day, in UTC. Until then a failure counts as “Excepted”: not failing, and not compliant either. "
                       "“Run fix…” and --fail-on-noncompliant leave these machines out.\n\nIt also ends when the rule's test or group changes."), true));
    form->addRow(QStringLiteral("Reason"), m_reason);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Cancel);
    auto *make = buttons->addButton(QStringLiteral("Allow"), QDialogButtonBox::AcceptRole);
    make->setDefault(true);
    connect(buttons, &QDialogButtonBox::accepted, this, &ExceptionDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    auto *l = new QVBoxLayout(this);
    l->addLayout(form);
    l->addWidget(m_problem);
    l->addWidget(buttons);
}

QJsonObject ExceptionDialog::body() const { return {{"reason", m_reason->text().trimmed()}, {"until", m_until->date().toString(Qt::ISODate)}}; }

void ExceptionDialog::accept()
{
    fleet::RuleException e;
    std::string why;
    const bool ok = fleet::RuleException::read(QtJson::fromQt(body()), base::Time::now(), &e, &why);
    DialogParts::say(m_problem, ok ? QString() : m_reason->text().trimmed().isEmpty() ? QStringLiteral("Say why.") : QString::fromStdString(why) + u'.');
    if (ok) QDialog::accept();
}

} // namespace updraft::fleet_ui
