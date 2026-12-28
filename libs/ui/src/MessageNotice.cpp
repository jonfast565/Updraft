#include "updraft/ui/MessageNotice.h"

#include <QDateTime>
#include <QLocale>

namespace updraft::ui
{

MessageNotice::MessageNotice(const client::ReceivedMessage& message, QObject* parent)
    : Notice(parent),
      m_message(message)
{
    make("MessageNoticeView", "notice");
}

QString MessageNotice::signer(const client::ReceivedMessage& m)
{
    const QString by = QString::fromStdString(m.by);

    return by.size() > 40 ? by.left(39) + u'…' : by;
}

QString MessageNotice::from() const
{
    const QDateTime at = QDateTime::fromSecsSinceEpoch(
        std::chrono::duration_cast<std::chrono::seconds>(m_message.sent.time_since_epoch()).count());
    const QString when = QLocale().toString(at, at.date() == QDate::currentDate() ? tr("HH:mm") : tr("MMM d, HH:mm"));

    return m_message.by.empty() ? when : tr("From %1, %2").arg(signer(m_message), when);
}

void MessageNotice::close()
{
    window()->hide();
    emit closed();
}

} // namespace updraft::ui
