// +--------------------------------------------------------------------------------------------------+
// | File:        OldClients.h                                                                        |
// | Description: The way in for systems that cannot do TLS (docs/old-systems.md), over plain HTTP on |
// |              a port of its own: the same requests as /v1/enroll, v1/report and /v1/renew, and    |
// |              the machine's side of a desktop session at the relay (/v1/desk/<session>/agent),    |
// |              sealed between the machine's key and this server's (model::SealedPost).             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "DeskRelay.h"
#include "FilesApi.h"
#include "LiveChannel.h"
#include "MachineRegister.h"
#include "ServerApprover.h"
#include "UpdateFolder.h"
#include "updraft/httpserver/HttpServer.h"
#include "updraft/httpserver/Request.h"
#include "updraft/httpserver/TrustedProxies.h"

#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>

// The way in for systems that cannot do TLS (docs/old-systems.md), over plain HTTP on a port of its own: the same
// requests as /v1/enroll,
// /v1/report and /v1/renew, and the machine's side of a desktop session at the relay (/v1/desk/<session>/agent), sealed
// /between the machine's key and this server's (model::SealedPost). The update folder is there too, if there is one.
//
//   POST /v1/fleet  the fleet's root and trust file for whoever has a code (discover::FleetPapers), not sealed
//   GET  /v1/old  -> {"key"}      this server's key; the client asks its trust file whether that is one of the fleet's
//   servers POST /v1/old  sealed request  -> sealed answer, always 200; an error outside of it only says that nothing
//   could be opened
class OldClients
{
public:
    using Answer = ServerApprover::Answer;
    using Handler = std::function<Answer(const updraft::http::Request&)>; // under the lock
    static constexpr const char* kNeedsApprover =
        "old-clients-port needs approve-as and approval-keys: the machines seal what they send for this server's key";

    OldClients(std::mutex& lock, ServerApprover& approver, MachineRegister& machines, const UpdateFolder& updates,
               DeskRelay& desk, FilesApi& files, LiveChannel& live, Handler handle)
        : m_lock(lock),
          m_approver(approver),
          m_machines(machines),
          m_updates(updates),
          m_desk(desk),
          m_files(files),
          m_live(live),
          m_handle(std::move(handle))
    {}

    bool start(const std::string& bind, int port, const updraft::http::TrustedProxies& proxies, std::string* err);

    void stop() { m_http.reset(); }

    std::uint16_t port() const { return m_http ? m_http->port() : 0; } // 0 = off

private:
    using Json = updraft::base::Json;

    static updraft::base::Json note(const char* code, const char* why);

    void serve(const updraft::http::ResponderPtr& s, const updraft::http::Request& r);
    void post(const updraft::http::ResponderPtr& s, const updraft::http::Request& r);

    // A sealed request, opened. `shared`: what the two keys agree on. nullopt: refused, and `s` has its answer.
    struct Opened
    {
        updraft::http::Request inner;
        std::string from; // the key it was sealed with
        std::string shared;
        std::string answerKey;
    };

    std::optional<Opened> opened(const updraft::http::ResponderPtr& s, const updraft::http::Request& r,
                                 std::string_view sealed) const;

    // {"link", "ticket", "hold": milliseconds, "parcel": live::Parcel} -> {"parcel"}. The machine asks one thing at a
    // time, so one request does both ways.
    void share(const updraft::http::ResponderPtr& s, const updraft::http::Request& inner, const std::string& answerKey);

    // The same for the whole session: a WebSocket that stays open, both ways at once. Its request has the sealed one
    // ({"link", "ticket"}) in a header, and what goes over it is in LineProof's frames.
    void line(const updraft::http::ResponderPtr& s, const updraft::http::Request& r);

    // /v1/live: whether anything waits for the machine, answered at once. It may keep no line open, so it asks again.
    void live(const updraft::http::ResponderPtr& s, const updraft::http::Request& inner, const std::string& answerKey);

    void files(const updraft::http::ResponderPtr& s, updraft::http::Request inner, const std::string& answerKey);

    std::mutex& m_lock;
    ServerApprover& m_approver;
    MachineRegister& m_machines;
    const UpdateFolder& m_updates;
    DeskRelay& m_desk;
    FilesApi& m_files;
    LiveChannel& m_live;
    Handler m_handle;
    std::unique_ptr<updraft::http::HttpServer> m_http;
};
