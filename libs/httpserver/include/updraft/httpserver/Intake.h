// +--------------------------------------------------------------------------------------------------+
// | File:        Intake.h                                                                            |
// | Description: One connection's request so far, whichever transport carries it.                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/httpserver/HttpServer.h"
#include "updraft/httpserver/Peer.h"

#include <string>

namespace updraft::http
{

// One connection's request so far, whichever transport carries it. It answers 400/413 itself and calls the handler
// once with a complete request; bytes after that are ignored.
class UPDRAFT_HTTPSERVER_EXPORT Intake
{
public:
    Intake(const HttpServer::Options& o, const HttpServer::Handler& h, ResponderPtr r, Peer peer = {})
        : m_opt(o),
          m_handler(h),
          m_responder(std::move(r)),
          m_peer(std::move(peer))
    {}

    void feed(const char* data, std::size_t size);

    bool done() const { return m_done; }

private:
    void refuse(int status, const char* message);
    static constexpr std::size_t kMaxHead = 64 * 1024;

    const HttpServer::Options& m_opt;
    const HttpServer::Handler& m_handler;
    ResponderPtr m_responder;
    Peer m_peer;
    std::string m_buf;
    // no end of the head before this; with the head there, how long all of it is
    std::size_t m_searched = 0;
    std::size_t m_whole = 0;
    bool m_done = false;
};

} // namespace updraft::http
