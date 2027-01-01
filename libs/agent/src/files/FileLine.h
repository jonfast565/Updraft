// +--------------------------------------------------------------------------------------------------+
// | File:        FileLine.h                                                                          |
// | Description: This machine's requests to the fleet server's shelf, where the files of commands    |
// |              lie.                                                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_config/MachineIdentity.h"
#include "updraft/files/Shelf.h"
#include "updraft/io/HttpClient.h"
#include "updraft/io/Scheduler.h"

#include <memory>
#include <string>

namespace updraft::agent
{

// This machine's requests to the fleet server's shelf, where the files of commands lie. The shelves it gives out may be
// used on any thread; the requests are made on the engine's, each signed with the machine's key.
class FileLine : public std::enable_shared_from_this<FileLine>
{
public:
    struct Options
    {
        std::string reportUrl; // ".../v1/report"
        std::string userAgent;
    };

    FileLine(io::Scheduler& scheduler, std::unique_ptr<io::HttpClient> http, MachineIdentity& identity, Options options)
        : m_scheduler(scheduler),
          m_http(std::move(http)),
          m_identity(identity),
          m_opt(std::move(options))
    {}

    std::shared_ptr<files::Shelf> shelf(const std::string& command);

private:
    class OneShelf;

    // What is asked for, as the path behind /v1/files/.
    void send(const std::string& what, std::string body, bool wantsBytes, files::Shelf::Done done);
    static files::Shelf::Answer read(int status, std::string bytes, bool wantsBytes);

    io::Scheduler& m_scheduler;
    std::unique_ptr<io::HttpClient> m_http;
    MachineIdentity& m_identity;
    Options m_opt;
};

} // namespace updraft::agent
