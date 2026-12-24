#include "updraft/ui/UpdateForms.h"

#include <QComboBox>
#include <QDateTimeEdit>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QPushButton>

#include <algorithm>

namespace updraft::ui {

ChannelForm::ChannelForm(const QString &product, const QString &current, QWidget *parent)
    : FormDialog(tr("Channel of %1").arg(product), tr("Change channel"), parent), m_list(new QComboBox), m_other(new QLineEdit)
{
    QStringList known{QStringLiteral("stable"), QStringLiteral("beta")};
    if (!current.isEmpty() && !known.contains(current)) known.prepend(current);
    m_list->addItems(known);
    m_list->addItem(tr("Other…"));
    m_list->setCurrentIndex(std::max(0, int(known.indexOf(current))));
    m_other->setMaxLength(64);
    m_other->setMinimumWidth(240);
    ui_style::FieldCheck *name = addField(tr("Name"), m_other, [this] { return typed() ? problem(m_other->text().trimmed()) : QString(); });
    form()->insertRow(0, tr("Channel"), m_list);
    m_list->setAccessibleName(tr("Channel"));
    const auto follow = [this, name, current] {
        form()->setRowVisible(name, typed());
        checks()->setBlocked(channel() == current ? tr("%1 follows this channel now.").arg(current) : QString());
        name->recheck();
    };
    connect(m_list, &QComboBox::currentIndexChanged, this, follow);
    connect(m_other, &QLineEdit::textChanged, this, follow);
    follow();
}

bool ChannelForm::typed() const { return m_list->currentIndex() == m_list->count() - 1; }
QString ChannelForm::channel() const { return typed() ? m_other->text().trimmed() : m_list->currentText(); }

QString ChannelForm::problem(const QString &channel)
{
    if (channel.isEmpty()) return tr("Type the channel's name.");
    if (channel.size() > 64) return tr("At most 64 characters.");
    const bool plain = std::all_of(channel.begin(), channel.end(), [](QChar c) { return c.isPrint(); });
    return plain ? QString() : tr("Letters, digits and signs only.");
}

InstallTimeForm::InstallTimeForm(const QString &what, const QDateTime &suggested, QWidget *parent)
    : FormDialog(tr("Install %1 later").arg(what), tr("Set time"), parent), m_edit(new QDateTimeEdit(suggested))
{
    m_edit->setCalendarPopup(true);
    m_edit->setDisplayFormat(QLocale().dateFormat(QLocale::ShortFormat) + u' ' + QLocale().timeFormat(QLocale::ShortFormat));
    m_edit->setMinimumWidth(220);
    addField(tr("Date and time"), m_edit, [this] { return problem(at(), QDateTime::currentDateTime()); });
}

QDateTime InstallTimeForm::at() const { return m_edit->dateTime(); }

QString InstallTimeForm::problem(const QDateTime &at, const QDateTime &now)
{
    if (!at.isValid()) return tr("Pick a date and time.");
    if (at <= now) return tr("Pick a time that is still to come.");
    return at > now.addYears(1) ? tr("Pick a time within a year.") : QString();
}

} // namespace updraft::ui
