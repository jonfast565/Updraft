#include "OutputChunks.h"

#include <algorithm>
#include <cctype>

using updraft::base::Json;

bool OutputChunks::allOf(const std::string& s, std::size_t min, std::size_t max, bool (*ok)(char))
{
    return s.size() >= min && s.size() <= max && std::ranges::all_of(s, ok);
}

bool OutputChunks::validResult(const std::string& machine, const std::string& command, const std::string& outcome,
                               const std::string& code)
{
    const auto hex = [](char ch)
    {
        return (ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f');
    };

    const auto idChar = [](char ch)
    {
        return std::isalnum(static_cast<unsigned char>(ch)) || ch == '.' || ch == '_' || ch == '-';
    };

    const auto codeChar = [](char ch)
    {
        return (ch >= 'a' && ch <= 'z') || ch == '-';
    };

    const bool knownOutcome = outcome == "applied" || outcome == "refused" || outcome == "failed";

    return allOf(machine, 8, 64, +hex) && allOf(command, 1, 64, +idChar) && knownOutcome &&
           allOf(code, 0, 24, +codeChar);
}

Json OutputChunks::page(const std::string& log, const std::string& machine, std::int64_t after) const
{
    const auto rows = m_db.query(
        "SELECT seq, stream, data FROM command_output WHERE command = ? AND machine = ? AND seq > ? ORDER BY seq LIMIT ?",
        { log, machine, after, std::int64_t(kMaxChunksPerPage) });
    Json chunks = Json::Array{};
    std::int64_t next = after;

    for (const updraft::db::Row& q : rows ? *rows : updraft::db::Rows{})
    {
        next = q.integer(0);
        chunks.push(Json().set("seq", next).set("stream", q.text(1)).set("data", q.text(2)));
    }

    Json out;

    return out.set("chunks", std::move(chunks))
        .set("next", next)
        .set("more", rows && rows->size() == std::size_t(kMaxChunksPerPage));
}
