#include "updraft/fleet_forms/MessageForm.h"

#include "updraft/base/Version.h"
#include "updraft/base/VersionRange.h"
#include "updraft/qt_convert/QtTime.h"

#include <utility>

namespace updraft::fleet_ui
{

void MessageForm::begin()
{
    m_title.clear();
    m_text.clear();
    m_urgent = false;
    emit changed();
}

void MessageForm::setTitle(const QString& t)
{
    if (std::exchange(m_title, t) != t)
    {
        emit changed();
    }
}

void MessageForm::setText(const QString& t)
{
    if (std::exchange(m_text, t) != t)
    {
        emit changed();
    }
}

void MessageForm::setUrgent(bool on)
{
    if (std::exchange(m_urgent, on) != on)
    {
        emit changed();
    }
}

QString MessageForm::titleProblem() const
{
    return m_title.isEmpty() ? QString()
                             : QString::fromStdString(fleet::UserMessage::titleProblem(m_title.toStdString()));
}

QString MessageForm::textProblem() const
{
    return m_text.isEmpty() ? QString() : QString::fromStdString(fleet::UserMessage::textProblem(m_text.toStdString()));
}

QString MessageForm::room() const
{
    const qsizetype left = qsizetype(fleet::UserMessage::kMaxText) - m_text.size();

    return left == 1 ? tr("1 character left") : tr("%1 characters left").arg(left);
}

QString MessageForm::problem() const
{
    const std::string title = fleet::UserMessage::titleProblem(m_title.toStdString());

    return QString::fromStdString(title.empty() ? fleet::UserMessage::textProblem(m_text.toStdString()) : title);
}

QString MessageForm::sentence() const
{
    return (m_urgent ? tr("Urgent message: %1") : tr("Message: %1")).arg(m_title);
}

QString MessageForm::takenBy() const
{
    return tr(
        "Updraft shows it on each machine with your name, as soon as somebody uses that machine. You see on which machines it was shown, but not who read it. A machine nobody uses until the command runs out never shows it.\n\nThe fleet server can read the message.");
}

BuiltCommand MessageForm::build(const Order& o) const
{
    return fleet::CommandBuilder::buildMessage({ m_title.toStdString(), m_text.toStdString(), m_urgent }, o.target,
                                               QtTime::toStd(o.now), o.lastSerial, o.minutes);
}

} // namespace updraft::fleet_ui
