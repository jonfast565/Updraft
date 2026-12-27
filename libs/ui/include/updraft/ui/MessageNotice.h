// +--------------------------------------------------------------------------------------------------+
// | File:        MessageNotice.h                                                                     |
// | Description: One message of a publisher, whole, with who signed it.                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/client/ReceivedMessage.h"
#include "updraft/ui/Export.h"
#include "updraft/ui/Notice.h"

#include <QtQml/qqmlregistration.h>

namespace updraft::ui
{

// One message of a publisher, whole, with who signed it. It takes no focus when it appears.
class UPDRAFT_UI_EXPORT MessageNotice : public Notice
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by MessageController")
    Q_PROPERTY(QString headline READ headline CONSTANT FINAL)
    Q_PROPERTY(QString words READ words CONSTANT FINAL)
    Q_PROPERTY(QString from READ from CONSTANT FINAL) // "From Alex, 14:05"
    Q_PROPERTY(bool urgent READ urgent CONSTANT FINAL)
public:
    explicit MessageNotice(const client::ReceivedMessage& message, QObject* parent = nullptr);
    static QString signer(const client::ReceivedMessage& m);

    QString headline() const { return QString::fromStdString(m_message.message.title); }

    QString words() const { return QString::fromStdString(m_message.message.text); }

    QString from() const;

    bool urgent() const { return m_message.message.urgent; }

    Q_INVOKABLE void close();

signals:
    void closed();

private:
    client::ReceivedMessage m_message;
};

} // namespace updraft::ui
