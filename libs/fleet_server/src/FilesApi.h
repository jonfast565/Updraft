// +--------------------------------------------------------------------------------------------------+
// | File:        FilesApi.h                                                                          |
// | Description: Files for and from machines by command (FileShelf).                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "AuditLog.h"
#include "Caller.h"
#include "CommandQueue.h"
#include "FileQueueStore.h"
#include "FileShelf.h"
#include "updraft/base/Json.h"
#include "updraft/fleet/Command.h"
#include "updraft/httpserver/HttpServer.h"
#include "updraft/httpserver/Request.h"

#include <memory>
#include <optional>
#include <string>
#include <vector>

// Files for and from machines by command (FileShelf). People:
//
//   GET    /admin/files                                  -> {"on", "bytes", "limit"}
//   POST   /admin/files {"name", "size"}                 -> {"have": chunks}; the same one again goes on
//   PUT    /admin/files/<name>/<chunk>                   whole chunks from there on -> {"have"}; 409: from there
//   instead DELETE /admin/files/<name>                           gives up, before a command names it
//   GET    /admin/file-queue                            -> {"machines": [{machine, received, open, thousandths}]}
//   GET    /admin/file-queue/<machine>                  -> {"received", "open", "thousandths", "sealed"}
//   GET    /admin/files/<command>                        -> {"parcels": [{machine, size, have, ready, letter}]}
//   GET    /admin/files/<command>/<machine>/<chunk>/<count>   the bytes of these chunks
//
// Machines, each for a command that names it and with everything that counts in the path, which its proof covers:
//
//   POST /v1/files/<command>/get/<chunk>/<count>         the bytes
//   POST /v1/files/<command>/begin {"size", "letter"}    -> {"have"}
//   POST /v1/files/<command>/put/<chunk>                 -> {"have"}
class FilesApi
{
public:
    using Json = updraft::base::Json;
    using ResponderPtr = updraft::http::ResponderPtr;
    using Request = updraft::http::Request;

    FilesApi(FileShelf& shelf, FileQueueStore queues, CommandQueue& commands, AuditLog& audit)
        : m_shelf(shelf),
          m_queues(queues),
          m_commands(commands),
          m_audit(audit)
    {}

    bool handle(const ResponderPtr& s, const Request& r, const Caller& by); // false for a path it does not own

    static bool isMachines(const std::string& path) { return path.starts_with("/v1/files/"); }

    struct Told
    {
        int status = 200;
        Json body;
        std::string bytes; // instead of it, when there are some
    };

    Told tell(const Request& r, const std::string& machine); // that proved who it is
    static void send(const ResponderPtr& s, const Told& t);

    // Why this command can't go out, as far as its files go; "" = it may, and they are its own from now on.
    std::string claim(const updraft::fleet::Command& c, updraft::base::TimePoint now);

private:
    static constexpr std::uint64_t kAtOnce = 64; // chunks of one answer

    // what machines say of their queues: of all in numbers, or one's own words, which are sealed
    void queue(const ResponderPtr& s, const std::vector<std::string>& parts);
    void one(const ResponderPtr& s, const Request& r, const std::vector<std::string>& parts, const Caller& by);
    Told chunks(const std::string& name, const std::string& chunk, const std::string& count) const;
    std::optional<updraft::fleet::Command> jobFor(const std::string& command, const std::string& machine) const;
    static Told told(const FileShelf::Answer& a);
    static std::optional<std::uint64_t> number(const std::string& text);

    FileShelf& m_shelf;
    FileQueueStore m_queues;
    CommandQueue& m_commands;
    AuditLog& m_audit;
};
