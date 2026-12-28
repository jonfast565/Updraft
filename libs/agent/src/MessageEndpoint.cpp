#include "updraft/agent/MessageEndpoint.h"

#include "updraft/agent/ConsoleUser.h"
#include "updraft/agent/DeskEndpoint.h"
#include "updraft/agent/MessageKeeper.h"
#include "updraft/ipc/Client.h"

namespace updraft::agent
{

using base::Json;
using ipc::Reply;

MessageEndpoint::MessageEndpoint(io::Reactor& reactor, MessageKeeper& keeper, Scope scope)
    : m_scope(scope),
      m_keeper(keeper),
      m_server(reactor,
               [this](const std::string& m, const Json& p)
               {
                   return handle(m_keeper, m, p);
               })
{
    const auto who = [this](const ipc::Peer& peer)
    {
        return DeskEndpoint::authorize(m_scope, peer, &ConsoleUser::is).empty()
                   ? std::string()
                   : std::string("refused: only the user at this machine's screen");
    };

    m_server.setAdmission(who, 4, 16);

    auto authorizer = [who](const std::string&, const ipc::Peer& peer)
    {
        return who(peer);
    };

    m_server.setAuthorizer(std::move(authorizer));
}

bool MessageEndpoint::listen(const std::string& agentName, std::string* err)
{
    m_server.setOpenToUsers(m_scope == Scope::System);
    return m_server.listen(ipc::Client::messagesName(agentName), m_scope == Scope::System, err);
}

void MessageEndpoint::announce()
{
    m_server.broadcast("messagesChanged", Json().set("messages", m_keeper.view()));
}

Reply MessageEndpoint::handle(MessageKeeper& keeper, const std::string& method, const Json& params)
{
    if (method == "messages")
    {
        return Reply::ok(Json().set("messages", keeper.view()));
    }

    if (method != "messageShown")
    {
        return Reply::fail("unknown method '" + method + "'");
    }

    return keeper.shown(params["id"].asString()) ? Reply::ok() : Reply::fail("no such message");
}

} // namespace updraft::agent
