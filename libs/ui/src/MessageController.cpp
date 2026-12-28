#include "updraft/ui/MessageController.h"

#include "updraft/ui_style/Icons.h"

#include <algorithm>

namespace updraft::ui
{

using client::ReceivedMessage;

MessageController::MessageController(const QStringList& agents, notify::Notifier* notifier, QObject* parent,
                                     int everyMs)
    : QObject(parent),
      m_notifier(notifier)
{
    m_action.setIcon(ui_style::icon(ui_style::Glyph::Info));
    m_action.setVisible(false);

    const auto onTriggered = [this]
    {
        open(true);
    };

    connect(&m_action, &QAction::triggered, this, onTriggered);

    const auto onClicked = [this](const QString& action)
    {
        if (action == QLatin1String(kAction))
        {
            open(true);
        }
    };

    connect(m_notifier, &notify::Notifier::clicked, this, onClicked);

    for (const QString& name : agents)
    {
        auto otherClient = std::make_unique<client::MessageClient>(m_reactor, name.toStdString());

        otherClient->setEvery(std::chrono::milliseconds(everyMs));

        const auto onMessages = [this, from = otherClient.get()](const std::vector<ReceivedMessage>& w)
        {
            onWaiting(from, w);
        };

        otherClient->onChanged(onMessages);
        m_clients.push_back(std::move(otherClient));
    }
}

MessageController::~MessageController()
{
    delete m_notice;
}

void MessageController::start()
{
    for (const auto& c : m_clients)
    {
        c->start();
    }
}

// Those the agent took back before anybody saw them go; those that were shown stay to be read.
void MessageController::onWaiting(client::MessageClient* from, const std::vector<ReceivedMessage>& waiting)
{
    const auto listed = [&](const std::string& id)
    {
        const auto hasId = [&](const ReceivedMessage& m)
        {
            return m.id == id;
        };

        return std::ranges::any_of(waiting, hasId);
    };

    const auto known = [&](const std::string& id)
    {
        const auto matches = [&](const Unread& u)
        {
            return u.from == from && u.message.id == id;
        };

        return std::ranges::any_of(m_unread, matches);
    };

    const auto has = [&](const Unread& u)
    {
        return u.from == from && !u.told && !listed(u.message.id);
    };

    std::erase_if(m_unread, has);

    for (const ReceivedMessage& m : waiting)
    {
        if (!known(m.id))
        {
            arrived(m, from);
        }
    }

    update();

    if (!m_notice)
    {
        open(false);
    }
}

void MessageController::arrived(const ReceivedMessage& m, client::MessageClient* from)
{
    m_unread.push_back({ from, m });

    if (m.message.urgent)
    {
        return; // open() shows it
    }

    const QString by = MessageNotice::signer(m);
    const QString title = QString::fromStdString(m.message.title);
    if (m_notifier->notify(
    {
        QStringLiteral("messages"), QStringLiteral("message/") + QString::fromStdString(m.id),
        by.isEmpty() ? title : tr("%1: %2").arg(by, title), QString::fromStdString(m.message.text),
        notify::Severity::Info, QLatin1String(kAction)
    }))
    {
        tell(&m_unread.back());
    }
}

void MessageController::tell(Unread* u)
{
    if (std::exchange(u->told, true))
    {
        return;
    }

    u->from->shown(u->message.id);
}

// The next to read: any of them for somebody who asked, else only an urgent one.
void MessageController::open(bool all)
{
    m_all = m_all || all;

    if (m_notice)
    {
        return m_notice->show();
    }

    const auto matches = [this](const Unread& u)
    {
        return m_all || u.message.message.urgent;
    };

    const auto it = std::ranges::find_if(m_unread, matches);

    if (it == m_unread.end())
    {
        m_all = false;
        return;
    }

    m_shown = it->message.id;
    m_notice = new MessageNotice(it->message);
    connect(m_notice, &MessageNotice::closed, this, &MessageController::closed);
    m_notice->show();
    tell(&*it);
}

// Not deleted at once: it is its own button that closes it.
void MessageController::closed()
{
    m_notice->deleteLater();
    m_notice = nullptr;

    const auto matches = [this](const Unread& u)
    {
        return u.message.id == m_shown;
    };

    std::erase_if(m_unread, matches);
    update();
    open(false);
}

void MessageController::update()
{
    m_action.setVisible(!m_unread.empty());
    m_action.setText(m_unread.size() == 1 ? tr("Read message") : tr("Read %1 messages").arg(m_unread.size()));
}

} // namespace updraft::ui
