// +--------------------------------------------------------------------------------------------------+
// | File:        ReportOutbox.h                                                                      |
// | Description: The fleet-report outbox: records wait in a store until the report server takes      |
// |              them.                                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/Export.h"
#include "updraft/base/Json.h"
#include "updraft/io/HttpClient.h"
#include "updraft/io/HttpRequest.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace updraft::agent
{

// The fleet-report outbox: records wait in a store until the report server takes them. One upload at a time, at most
// 20 records each; a 2xx drops them, 400/413 drops them with a warning (the server will never take them), anything
// else keeps them for the next try. Each request is signed by the machine, so nothing is sent before it has joined.
class UPDRAFT_AGENT_EXPORT ReportOutbox
{
public:
    // Where records wait (the agent's state db); each record is one JSON object, as text.
    class Store
    {
    public:
        virtual ~Store() = default;
        virtual void add(const std::string& record, int cap) = 0; // the oldest go once there are more than cap
        virtual std::vector<std::pair<std::int64_t, std::string>> oldest(int limit) const = 0;
        virtual void drop(const std::vector<std::int64_t>& ids) = 0;
        virtual int count() const = 0;
    };

    struct Settings
    {
        std::string url;
        std::string userAgent;
        bool commands = false; // take fleet commands from the same exchange
    };

    struct Hooks
    {
        std::function<std::string(const std::string& method, const std::string& url, const std::string& body)>
            authorization; // "": it has not joined
        std::function<bool(const base::Json& answer)>
            refused; // 401, 403 or 409 and why; true = send the same once more, now
        std::function<void(const base::Json& answer)> taken; // the whole answer, before the commands in it
        std::function<base::Json::Object()> fields; // what goes with the reports: machine, host groups, last serial
        std::function<void(const base::Json&)> onCommands; // the answer's "commands" array
        std::function<void(const std::string& json, const std::string& sigFile, const std::string& roots)>
            onTrust; // the answer's "trust": a trust file this machine has not seen
        std::function<void(const std::string&)> warn;
        std::function<void(bool there)> heard; // a fleet server answered, whatever it said, or nobody did; may be empty
        std::function<void(bool taken)> settled; // an exchange is over and no other one follows it
    };

    ReportOutbox(std::unique_ptr<Store> store, std::unique_ptr<io::HttpClient> http, Settings s, Hooks h);
    ~ReportOutbox();
    ReportOutbox(const ReportOutbox&) = delete;
    ReportOutbox& operator=(const ReportOutbox&) = delete;

    bool enabled() const { return !m_settings.url.empty(); }

    void queue(const std::string& record); // stored only; flush() sends
    void flush();
    void flushFresh(); // an exchange that begins after this call, even if one is under way

    // While settings are on trial. A connection that is open outlives a firewall that lets no new one through.
    void setNewConnections(bool on) { m_newConnections = on; }

    int begun() const { return m_begun; } // exchanges so far; inside `taken` the last one is the one that was answered

    int pending() const { return m_store->count(); }

    int room() const; // records it still takes before the oldest go

private:
    io::HttpRequest request(base::Json::Array reports) const;
    void onReply(int status, const std::string& answer, const std::vector<std::int64_t>& ids);
    void take(int status, const std::string& answer, const std::vector<std::int64_t>& ids);

    std::unique_ptr<Store> m_store;
    std::unique_ptr<io::HttpClient> m_http;
    Settings m_settings;
    Hooks m_hooks;
    int m_begun = 0;
    bool m_newConnections = false;
    bool m_inFlight = false;
    bool m_again = false;
    bool m_retried = false;
};

} // namespace updraft::agent
