// +--------------------------------------------------------------------------------------------------+
// | File:        QtConnection.h                                                                      |
// | Description: Answers one request over a Qt socket, from any thread.                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "SocketRef.h"
#include "updraft/httpserver/Responder.h"

#include <QTcpSocket>

namespace updraft::http
{

class QtConnection final : public Responder::Connection
{
public:
    explicit QtConnection(std::shared_ptr<SocketRef> ref)
        : m_ref(std::move(ref))
    {}

    void write(std::string bytes) override;

    void abort() override
    {
        const auto onSocketThread = [](QTcpSocket* s)
        {
            s->abort();
        };

        m_ref->onSocketThread(onSocketThread);
    }

    bool open() const override { return m_ref->open; }

private:
    std::shared_ptr<SocketRef> m_ref;
};

} // namespace updraft::http
