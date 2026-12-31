// +--------------------------------------------------------------------------------------------------+
// | File:        AuditExport.h                                                                       |
// | Description: Sends each entry of the server's record on, to a webhook and to syslog, on a thread |
// |              of its own: offer() only puts the entry in a bounded queue, so a slow or dead       |
// |              receiver never holds up a request.                                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/ThreadHandle.h"
#include "updraft/fleet/AuditEntry.h"
#include "updraft/io/EventLoop.h"
#include "updraft/io_curl/CurlHttpClient.h"
#include "Webhook.h"

#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <string>

// Sends each entry of the server's record on, to a webhook and to syslog, on a thread of its own: offer() only puts the
// entry in a bounded queue, so a slow or dead receiver never holds up a request. Entries still waiting when the server
// stops are not sent later; their numbers are missing at the receiver, which can ask GET /admin/audit?after=N for them.
class AuditExport
{
public:
    struct Options
    {
        std::string webhookUrl; // "" = no webhook
        std::string webhookSecret;
        bool syslog = false;
        std::function<void(const std::string&)> syslogWrite; // tests: instead of the platform's
        Webhook::Options webhook;                            // limits; url and secret come from above

        bool on() const { return !webhookUrl.empty() || syslog; }
    };

    explicit AuditExport(Options o)
        : m_opt(std::move(o))
    {}

    ~AuditExport();
    AuditExport(const AuditExport&) = delete;
    AuditExport& operator=(const AuditExport&) = delete;

    static std::string problem(const Options& o); // "" when start() can use them
    void start();
    void offer(const updraft::fleet::AuditEntry& e); // any thread
    std::int64_t takeDropped(std::string* reason);   // any thread; since the last call

private:
    void lost(const std::string& reason); // counts one entry; takes the lock
    void drain();                         // the loop's thread, like everything the webhook does

    Options m_opt;
    updraft::io::EventLoop m_loop;
    std::unique_ptr<updraft::io::CurlHttpClient> m_http;
    std::unique_ptr<Webhook> m_webhook;
    std::mutex m_lock; // the three below
    std::deque<std::string> m_inbox;
    std::int64_t m_dropped = 0;
    std::string m_reason;
    updraft::base::ThreadHandle m_thread;
};
