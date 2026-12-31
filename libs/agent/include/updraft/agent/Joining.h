// +--------------------------------------------------------------------------------------------------+
// | File:        Joining.h                                                                           |
// | Description: Joins this machine to its fleet server with a code, and renews its key when it is   |
// |              due.                                                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/Export.h"
#include "updraft/agent_config/MachineIdentity.h"
#include "updraft/base/Result.h"
#include "updraft/io/HttpClient.h"

#include <functional>
#include <memory>
#include <string>

namespace updraft::agent
{

// Joins this machine to its fleet server with a code, and renews its key when it is due. One request at a time.
class UPDRAFT_AGENT_EXPORT Joining
{
public:
    struct Result
    {
        bool ok = false;
        // of the server's answer: "code", "known", "shut-out", ...; code "" = it could not be reached
        std::string code;
        std::string message;
    };

    using Done = std::function<void(const Result&)>;

    // `reportUrl`: report.url. The other addresses are beside it.
    Joining(MachineIdentity& identity, std::unique_ptr<io::HttpClient> http, std::string reportUrl,
            std::string userAgent);

    bool busy() const { return m_busy; }

    void join(const std::string& codeText, const std::string& machine, Done done);
    void renewIfDue(base::TimePoint now, Done done); // `done` is called only when something was asked for

private:
    std::string beside(const std::string& path) const;
    void send(const std::string& url, const base::Json& body, const std::string& authorization,
              std::function<bool(const base::Json&, std::string*)> take, Done done);

    MachineIdentity& m_identity;
    std::unique_ptr<io::HttpClient> m_http;
    std::string m_url;
    std::string m_userAgent;
    bool m_busy = false;
};

} // namespace updraft::agent
