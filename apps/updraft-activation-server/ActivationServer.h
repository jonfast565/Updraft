// +--------------------------------------------------------------------------------------------------+
// | File:        ActivationServer.h                                                                  |
// | Description: The license activation server for installers, with admin endpoints and faults that  |
// |              tests switch on.                                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
// A license activation server for installers built with `Activation` (see docs/uds-grammar.md, "License activation").
// Standard C++ on libs/httpserver, so the test faults below are exact: a stalled answer, a dropped connection, a
// broken body.
//
//   POST /v1/activate                          the installers' endpoint
//   POST /v1/deactivate                        uninstall frees a seat {product, key_sha256, machine_id, nonce}
//   GET  /health
//   admin (Authorization: Bearer <admin token>):
//   GET    /admin/keys                          list keys (with their activations)
//   POST   /admin/keys                          add or replace {key, edition, seats, expires, product, values}
//   DELETE /admin/keys/KEY                      remove a key and its activations
//   POST   /admin/keys/KEY/revoke               keep the key, refuse it from now on
//   GET    /admin/activations[/KEY]             list activations
//   DELETE /admin/activations/KEY[/MACHINE]     remove activations (frees seats)
//   POST   /admin/fault {mode, ms, count}       misbehave on the next activation requests (tests)
//   POST   /admin/reset                         forget all keys, activations and faults
#include "LicenseBook.h"
#include "updraft/base/ThreadHandle.h"
#include "updraft/httpserver/HttpServer.h"
#include "updraft/httpserver/Request.h"
#include "updraft/httpserver/WebSocket.h"
#include "updraft/io/EventLoop.h"

#include <memory>
#include <mutex>
#include <string>
#include <vector>

class ActivationServer
{
public:
    struct Options
    {
        std::string bindAddress = "127.0.0.1";
        std::uint16_t port = 0; // 0 = any free port
        std::string dataFile;   // "" = in memory only
        // Answers are signed by a service account with the right `activation`; with no key they are not signed.
        std::string approvalKey; // raw 64-byte Ed25519 secret key
        std::string
            // trust.json, with its .sig and roots.json beside it. Read for each answer: it is replaced now and then
            trustFile;
        std::string rootKey;    // of the certificate the installers know, 32 raw bytes
        std::string adminToken; // "" = no admin API
                                // PEM files: serve HTTPS
        std::string tlsCert;
        std::string tlsKey;
    };

    explicit ActivationServer(Options o);
    ~ActivationServer();
    ActivationServer(const ActivationServer&) = delete;
    ActivationServer& operator=(const ActivationServer&) = delete;
    bool start(std::string* err);

    std::uint16_t port() const { return m_server ? m_server->port() : 0; }

    std::string scheme() const { return m_opt.tlsCert.empty() ? "http" : "https"; }

private:
    using Json = updraft::base::Json;
    using ResponderPtr = updraft::http::ResponderPtr;
    using Request = updraft::http::Request;
    using Parts = std::vector<std::string>;
    enum class Fault
    {
        None,
        Refuse,
        Delay,
        Drop,
        Http500,
        Garbage,
        BadSignature
    };

    void handle(const ResponderPtr& s, const Request& r);
    void activate(const ResponderPtr& s, const Request& r, bool applyFault = true);
    void activateLate(const ResponderPtr& s, const Request& r); // after m_faultMs
    bool applyFault(Fault f, const ResponderPtr& s, const Request& r);
    void grant(const ResponderPtr& s, const Json& req, Fault fault);
    void deactivate(const ResponderPtr& s, const Request& r);
    void admin(const ResponderPtr& s, const Request& r);
    void adminFault(const ResponderPtr& s, const Request& r);
    void adminKeys(const ResponderPtr& s, const Request& r, const Parts& parts);
    void addKey(const ResponderPtr& s, const Request& r);
    Json activationsOf(const std::string& key) const;
    void adminActivations(const ResponderPtr& s, const Request& r, const Parts& parts);
    void reply(const ResponderPtr& s, int status, const Json& body, bool sign = false);
    std::string proven(const std::string& text, const std::string& key) const; // what installers check
    static void replyRaw(const ResponderPtr& s, int status, std::string_view body,
                         const updraft::http::Headers& headers = {});
    static Json message(bool ok, const std::string& text);
    static std::optional<Json> object(const std::string& body);
    void save();

    Options m_opt;
    std::mutex m_lock; // the state below: requests and delayed answers come from two threads
    LicenseBook m_book;
    Fault m_fault = Fault::None;
    int m_faultMs = 0;
    int m_faultCount = -1;           // -1 = until changed
    updraft::io::EventLoop m_timers; // delayed answers (Fault::Delay)
    updraft::base::ThreadHandle m_timerThread;
    std::unique_ptr<updraft::http::HttpServer> m_server;
};
