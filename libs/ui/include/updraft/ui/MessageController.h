// +--------------------------------------------------------------------------------------------------+
// | File:        MessageController.h                                                                 |
// | Description: Messages of the publishers for the person at the machine: a notification, or a      |
// |              window for an urgent one, and a menu item until each was opened.                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/client/MessageClient.h"
#include "updraft/client/ReceivedMessage.h"
#include "updraft/io/QtReactor.h"
#include "updraft/ui/Export.h"
#include "updraft/ui/MessageNotice.h"
#include "updraft/ui_style/Notifier.h"

#include <QAction>
#include <QObject>
#include <QPointer>
#include <QStringList>

#include <memory>
#include <vector>

namespace updraft::ui
{

// Messages of the publishers for the person at the machine: a notification, or a window for an urgent one, and a menu
// item until each was opened. The agent hears that one was shown only when it really was: one that is muted here waits
// in the menu.
class UPDRAFT_UI_EXPORT MessageController : public QObject
{
    Q_OBJECT
public:
    static constexpr const char* kAction = "message"; // of the notification: a click opens the message
    // `agents`: the agents' socket names, as QtAgentClient takes them.
    MessageController(const QStringList& agents, notify::Notifier* notifier, QObject* parent = nullptr,
                      int everyMs = 15000);
    ~MessageController() override;
    void start();

    QAction* menuAction() { return &m_action; } // hidden while there is nothing to read

    MessageNotice* notice() const { return m_notice; }

private:
    struct Unread
    {
        client::MessageClient* from;
        client::ReceivedMessage message;
        bool told = false; // the agent knows that it was shown
    };

    void onWaiting(client::MessageClient* from, const std::vector<client::ReceivedMessage>& waiting);
    void arrived(const client::ReceivedMessage& m, client::MessageClient* from);
    static void tell(Unread* u);
    void open(bool all);
    void closed();
    void update();

    io::QtReactor m_reactor; // before the clients, which run on it
    notify::Notifier* m_notifier;
    QAction m_action;
    std::vector<std::unique_ptr<client::MessageClient>> m_clients;
    std::vector<Unread> m_unread; // oldest first
    std::string m_shown;          // the one in the window
    bool m_all = false;           // the person is going through them
    QPointer<MessageNotice> m_notice;
};

} // namespace updraft::ui
