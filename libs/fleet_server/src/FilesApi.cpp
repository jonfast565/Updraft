#include "FilesApi.h"

#include "Replies.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Text.h"
#include "updraft/files/FileBook.h"

#include <algorithm>

using updraft::base::Crypto;
using updraft::base::Json;
using updraft::base::Text;
using updraft::base::Time;
using updraft::fleet::Command;
using updraft::http::HttpServer;

std::optional<std::uint64_t> FilesApi::number(const std::string& text)
{
    std::int64_t n = 0;

    return Text::toInt64(text, &n) && n >= 0 ? std::optional(std::uint64_t(n)) : std::nullopt;
}

FilesApi::Told FilesApi::told(const FileShelf::Answer& a)
{
    Json out = Json().set("have", std::int64_t(a.have)).set("ok", a.why.empty());

    if (!a.why.empty())
    {
        out.set("message", a.why);
    }

    return { a.status, std::move(out), {} };
}

void FilesApi::send(const ResponderPtr& s, const Told& t)
{
    if (t.bytes.empty())
    {
        return s->sendJson(t.status, t.body);
    }

    s->send(t.status, t.bytes, { { "Content-Type", "application/octet-stream" }, { "Cache-Control", "no-store" } });
}

FilesApi::Told FilesApi::chunks(const std::string& name, const std::string& chunk, const std::string& count) const
{
    const auto from = number(chunk);
    const auto many = number(count);
    std::string bytes;

    const FileShelf::Answer a = from && many && *many <= kAtOnce
                                    ? m_shelf.get(name, *from, *many, &bytes, Time::now())
                                    : FileShelf::Answer{ 400, 0, "expected a chunk, and how many" };

    return a.why.empty() ? Told{ 200, {}, std::move(bytes) } : told(a);
}

bool FilesApi::handle(const ResponderPtr& s, const Request& r, const Caller& by)
{
    if (r.path == "/admin/file-queue" || r.path.starts_with("/admin/file-queue/"))
    {
        queue(s, Text::split(r.path, '/'));
        return true;
    }

    if (r.path != "/admin/files" && !r.path.starts_with("/admin/files/"))
    {
        return false;
    }

    const auto parts = Text::split(r.path, '/'); // "", "admin", "files", ...
    if (parts.size() > 3)
    {
        one(s, r, parts, by);
        return true;
    }

    if (r.method == "GET")
    {
        s->sendJson(200, m_shelf.state().set("ok", true));
        return true;
    }

    const Json body = HttpServer::parseObject(r.body).value_or(Json());
    const std::int64_t size = body["size"].integer().value_or(0);
    const auto now = Time::now();
    const FileShelf::Answer a =
        m_shelf.begin(body["name"].asString(), std::uint64_t(std::max<std::int64_t>(0, size)), by.account.id, now);

    if (a.why.empty() && a.have == 0)
    {
        m_audit.changed("files-kept", body["name"].asString(), Json().set("size", size), now);
    }

    send(s, told(a));
    return true;
}

void FilesApi::queue(const ResponderPtr& s, const std::vector<std::string>& parts)
{
    if (parts.size() > 3)
    {
        return s->sendJson(200, m_queues.queue(parts[3]).set("ok", true));
    }

    const std::string since = Time::toIso(Time::now() - updraft::files::FileBook::kKept);

    s->sendJson(200, Json().set("machines", m_queues.queues(since)).set("ok", true));
}

void FilesApi::one(const ResponderPtr& s, const Request& r, const std::vector<std::string>& parts, const Caller& by)
{
    const std::string& id = parts[3];

    if (r.method == "GET" && parts.size() == 4)
    {
        return s->sendJson(200, Json().set("parcels", m_shelf.back(id)).set("ok", true));
    }

    if (r.method == "GET" && parts.size() == 7)
    {
        if (parts[5] == "0")
        {
            m_audit.read("files-read", id, parts[4], Time::now());
        }

        return send(s, chunks(FileShelf::nameOf(id, parts[4]), parts[5], parts[6]));
    }

    if (r.method == "DELETE" && parts.size() == 4)
    {
        return send(s, told(m_shelf.drop(id, by.account.id)));
    }

    const auto chunk = parts.size() == 5 ? number(parts[4]) : std::nullopt;

    if (r.method != "PUT" || !chunk)
    {
        return s->sendJson(404, Replies::message(false, "not found"));
    }

    send(s, told(m_shelf.put(id, by.account.id, *chunk, r.body, Time::now())));
}

std::optional<Command> FilesApi::jobFor(const std::string& command, const std::string& machine) const
{
    const auto stored = m_commands.envelope(command);
    std::string why;
    auto c = stored ? CommandQueue::open((*stored)["envelope"].dump(), &why) : std::nullopt;

    return c && c->action == updraft::fleet::CommandAction::FileJob && c->targets(machine, {}) ? c : std::nullopt;
}

FilesApi::Told FilesApi::tell(const Request& r, const std::string& machine)
{
    const auto parts = Text::split(r.path, '/'); // "", "v1", "files", command, what, ...
    const std::string what = parts.size() > 4 ? parts[4] : std::string();
    const auto job = jobFor(parts.size() > 3 ? parts[3] : std::string(), machine);

    if (!job)
    {
        return { 404, Replies::message(false, "no such command for this machine"), {} };
    }

    if (what == "get" && parts.size() == 7 && !job->fileJob.parcel.empty())
    {
        return chunks(job->fileJob.parcel, parts[5], parts[6]);
    }

    if (!job->fileJob.back)
    {
        return { 404, Replies::message(false, "this command gets nothing from a machine"), {} };
    }

    if (what == "begin" && parts.size() == 5)
    {
        const Json body = HttpServer::parseObject(r.body).value_or(Json());
        const auto letter = Crypto::fromBase64Up(body["letter"].asString(), 64 * 1024);
        const std::int64_t size = std::max<std::int64_t>(0, body["size"].integer().value_or(0));

        return told(m_shelf.beginBack(job->id, machine, std::uint64_t(size), letter.value_or(""), Time::now()));
    }

    const auto chunk = what == "put" && parts.size() == 6 ? number(parts[5]) : std::nullopt;

    return told(chunk ? m_shelf.putBack(job->id, machine, *chunk, r.body, Time::now())
                      : FileShelf::Answer{ 404, 0, "not found" });
}

std::string FilesApi::claim(const Command& c, updraft::base::TimePoint now)
{
    const auto& job = c.fileJob;

    if (c.action != updraft::fleet::CommandAction::FileJob || (job.parcel.empty() && !job.back))
    {
        return {};
    }

    std::string why = m_shelf.problem(job.parcel, job.size);

    if (why.empty() && !job.parcel.empty())
    {
        m_shelf.take(job.parcel, c.id, now);
    }

    return why;
}
