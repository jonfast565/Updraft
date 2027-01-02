#include "updraft/files/FileBook.h"

#include "updraft/files/Names.h"

#include <algorithm>
#include <array>

namespace updraft::files
{

using base::Json;
using base::Time;
using base::TimePoint;

namespace
{

constexpr std::array<const char*, 7> kStates{ "waiting", "running", "paused", "away", "done", "failed", "removed" };

} // namespace

const char* FileBook::name(State state)
{
    return kStates[std::size_t(state)];
}

std::optional<FileBook::State> FileBook::stateOf(const std::string& name)
{
    for (std::size_t i = 0; i < kStates.size(); ++i)
    {
        if (name == kStates[i])
        {
            return State(i);
        }
    }

    return std::nullopt;
}

bool FileBook::small(const Operation& op)
{
    const bool nothingToCarry = op.kind == Operation::Kind::MakeFolder || op.kind == Operation::Kind::Rename;

    return nothingToCarry || (op.bytes > 0 && op.bytes < kSmall);
}

std::vector<FileBook::Claim> FileBook::claims(const Operation& op)
{
    using Kind = Operation::Kind;

    std::vector<Claim> out;

    for (const std::string& path : op.paths)
    {
        if (op.kind != Kind::Send)
        {
            out.push_back({ Names::folded(path), op.kind != Kind::Get && op.kind != Kind::Copy });
        }

        if (op.kind == Kind::Send || op.kind == Kind::Copy || op.kind == Kind::Move)
        {
            out.push_back({ Names::folded(Names::join(op.to, Names::last(path))), true });
        }

        if (op.kind == Kind::Rename)
        {
            out.push_back({ Names::folded(Names::join(Names::folderOf(path), op.to)), true });
        }
    }

    return out;
}

// What is the same, above or below. Somebody who only reads minds only those who write.
std::uint64_t FileBook::holder(const Held& held, const Claim& claim)
{
    const auto& others = claim.writes ? held.all : held.written;

    for (std::size_t slash = 0; slash != std::string::npos; slash = claim.path.find('/', slash + 1))
    {
        if (const auto it = others.find(claim.path.substr(0, slash)); it != others.end())
        {
            return it->second;
        }
    }

    if (const auto it = others.find(claim.path); it != others.end())
    {
        return it->second;
    }

    const std::string below = claim.path + "/";
    const auto it = others.lower_bound(below);

    return it != others.end() && it->first.starts_with(below) ? it->second : 0;
}

void FileBook::arrange()
{
    Held held;
    for (Row& row : m_rows)
    {
        if (row.over())
        {
            continue;
        }

        const auto& claims = m_claims[row.op.number];
        std::uint64_t first = 0;

        for (const Claim& claim : claims)
        {
            first = first ? first : holder(held, claim);
        }

        for (const Claim& claim : claims)
        {
            held.all.try_emplace(claim.path, row.op.number);

            if (claim.writes)
            {
                held.written.try_emplace(claim.path, row.op.number);
            }
        }

        if (row.waitsFor != first)
        {
            row.waitsFor = first;
            row.revision = ++m_revision;
        }
    }
}

FileBook::Row* FileBook::at(std::uint64_t number)
{
    const auto isBefore = [](const Row& row)
    {
        return row.op.number;
    };

    const auto it = std::ranges::lower_bound(m_rows, number, {}, isBefore);

    return it != m_rows.end() && it->op.number == number ? &*it : nullptr;
}

const FileBook::Row* FileBook::find(std::uint64_t number) const
{
    return const_cast<FileBook*>(this)->at(number);
}

void FileBook::set(Row& row, State state, TimePoint now)
{
    row.state = state;
    row.changed = now;
    row.revision = ++m_revision;
    row.speed = 0;

    if (state != State::Running)
    {
        m_wanted.erase(row.op.number);
        m_measured.erase(row.op.number);
    }

    if (row.over())
    {
        m_claims.erase(row.op.number);
        row.progress.half.clear();
        row.waitsFor = 0;
        arrange();
    }
}

std::uint64_t FileBook::add(Operation op, TimePoint now)
{
    std::size_t open = 0;
    std::size_t paths = op.paths.size();

    for (const Row& row : m_rows)
    {
        open += row.over() ? 0 : 1;
        paths += row.op.paths.size();
    }

    // what is over makes room first
    while (!m_rows.empty() && (m_rows.size() >= kMost || paths > kMostPaths) && open < m_rows.size())
    {
        const auto old = std::ranges::find_if(m_rows, &Row::over);

        paths -= old->op.paths.size();
        m_rows.erase(old);
    }

    if (m_rows.size() >= kMost || paths > kMostPaths)
    {
        return 0;
    }

    Row row;
    row.op = std::move(op);
    row.op.number = ++m_last;
    row.op.asked = now;
    row.changed = now;
    row.revision = ++m_revision;

    m_claims[m_last] = claims(row.op);
    m_rows.push_back(std::move(row));
    arrange();
    return m_last;
}

const FileBook::Row* FileBook::next(bool smallOnly, TimePoint now)
{
    for (Row& row : m_rows)
    {
        if (row.state == State::Waiting && row.waitsFor == 0 && (!smallOnly || small(row.op)))
        {
            set(row, State::Running, now);
            m_wanted[row.op.number] = Wanted::Go;
            return &row;
        }
    }

    return nullptr;
}

FileBook::Wanted FileBook::wanted(std::uint64_t number) const
{
    const auto it = m_wanted.find(number);

    return it == m_wanted.end() ? Wanted::Remove : it->second;
}

void FileBook::progress(std::uint64_t number, const Progress& progress, TimePoint now)
{
    Row* row = at(number);

    if (!row || row->state != State::Running)
    {
        return;
    }

    auto& [bytes, since] = m_measured.try_emplace(number, progress.bytes, now).first->second;
    const auto passed = (now - since).count();
    if (passed >= 1000)
    {
        const std::uint64_t speed =
            progress.bytes > bytes ? (progress.bytes - bytes) * 1000 / std::uint64_t(passed) : 0;

        row->speed = row->speed ? (row->speed * 2 + speed) / 3 : speed;
        bytes = progress.bytes;
        since = now;
    }

    // now and then also when nothing moved, for whoever waits for it
    if (!row->begun || row->progress != progress || now - row->told > std::chrono::seconds(5))
    {
        row->revision = ++m_revision;
        row->told = now;
    }

    row->begun = true;
    row->progress = progress;
}

void FileBook::ended(std::uint64_t number, State state, const std::string& code, const std::string& detail,
                     TimePoint now)
{
    Row* row = at(number);

    if (!row || row->over())
    {
        return;
    }

    row->code = code;
    row->detail = detail;
    set(*row, state, now);
}

bool FileBook::pause(std::uint64_t number, TimePoint now)
{
    Row* row = at(number);

    if (!row || row->over() || row->state == State::Paused)
    {
        return false;
    }

    if (row->state == State::Running)
    {
        m_wanted[number] = Wanted::Pause;
        return true;
    }

    set(*row, State::Paused, now);
    return true;
}

bool FileBook::resume(std::uint64_t number, TimePoint now)
{
    Row* row = at(number);

    if (row && row->state == State::Running)
    {
        m_wanted[number] = Wanted::Go;
        return true;
    }

    if (!row || (row->state != State::Paused && row->state != State::Away))
    {
        return false;
    }

    set(*row, State::Waiting, now);
    return true;
}

bool FileBook::remove(std::uint64_t number, TimePoint now, std::string* half)
{
    Row* row = at(number);

    if (!row || row->over())
    {
        return false;
    }

    if (row->state == State::Running)
    {
        m_wanted[number] = Wanted::Remove;
        return true;
    }

    *half = row->progress.half;

    set(*row, State::Removed, now);
    return true;
}

void FileBook::back(const std::string& account, TimePoint now)
{
    for (Row& row : m_rows)
    {
        if (row.state == State::Away && row.op.account == account)
        {
            set(row, State::Waiting, now);
        }
    }
}

std::vector<std::string> FileBook::sweep(TimePoint now)
{
    std::vector<std::string> halves;

    const auto old = [&](const Row& row)
    {
        return now - row.changed > kKept;
    };

    const auto matches = [&](const Row& row)
    {
        return row.over() && old(row);
    };

    std::erase_if(m_rows, matches);

    for (Row& row : m_rows)
    {
        if (row.state == State::Away && old(row))
        {
            halves.push_back(row.progress.half);
            row.code = "away";
            set(row, State::Failed, now);
        }
    }

    std::erase(halves, std::string());
    return halves;
}

Json FileBook::rowJson(const Row& row)
{
    const Progress& p = row.progress;

    return Json()
        .set("number", std::int64_t(row.op.number))
        .set("operation", row.op.toJson())
        .set("other", std::int64_t(row.op.other))
        .set("by", row.op.by)
        .set("account", row.op.account)
        .set("command", row.op.command)
        .set("within", row.op.within)
        .set("asked", Time::toIso(row.op.asked))
        .set("state", name(row.state))
        .set("code", row.code)
        .set("detail", row.detail)
        .set("changed", Time::toIso(row.changed))
        .set("begun", row.begun)
        .set("half", p.half)
        .set("counted", p.counted)
        .set("bytes", std::int64_t(p.bytes))
        .set("of_bytes", std::int64_t(p.ofBytes))
        .set("items", std::int64_t(p.items))
        .set("of_items", std::int64_t(p.ofItems))
        .set("left", std::int64_t(p.left));
}

std::optional<FileBook::Row> FileBook::readRow(const Json& json)
{
    std::string why;
    Row row;
    const auto op = Operation::read(json["operation"], &why);
    const auto state = stateOf(json["state"].asString());
    const auto asked = Time::parseIso(json["asked"].asString());
    const auto changed = Time::parseIso(json["changed"].asString());

    if (!op || !state || !asked || !changed || json["number"].asInt() <= 0)
    {
        return std::nullopt;
    }

    const auto count = [&](const char* key)
    {
        return std::uint64_t(std::max<std::int64_t>(0, json[key].asInt()));
    };

    row.op = *op;
    row.op.number = count("number");
    row.op.other = count("other");
    row.op.by = json["by"].asString();
    row.op.account = json["account"].asString();
    row.op.command = json["command"].asString();
    row.op.within = json["within"].asString();
    row.op.asked = *asked;
    row.state = *state == State::Running ? State::Waiting : *state;
    row.code = json["code"].asString();
    row.detail = json["detail"].asString();
    row.changed = *changed;
    row.begun = json["begun"].asBool();

    row.progress =
    {
        json["counted"].asBool(),
        count("bytes"),
        count("of_bytes"),
        count("items"),
        count("of_items"),
        count("left"),
        {},
        json["half"].asString()
    };

    return row;
}

Json FileBook::toJson() const
{
    Json rows = Json(Json::Array());

    for (const Row& row : m_rows)
    {
        rows.push(rowJson(row));
    }

    return Json().set("last", std::int64_t(m_last)).set("operations", rows);
}

bool FileBook::load(const Json& json, TimePoint now)
{
    FileBook book;

    book.m_last = std::uint64_t(std::max<std::int64_t>(0, json["last"].asInt()));

    for (const Json& one : json["operations"].array())
    {
        auto row = readRow(one);

        if (!row || row->op.number > book.m_last || book.m_rows.size() >= kMost ||
            (!book.m_rows.empty() && row->op.number <= book.m_rows.back().op.number))
        {
            return false;
        }

        row->changed = std::min(row->changed, now);
        row->revision = ++book.m_revision;

        if (!row->over())
        {
            book.m_claims[row->op.number] = claims(row->op);
        }

        book.m_rows.push_back(std::move(*row));
    }

    book.arrange();

    *this = std::move(book);

    return true;
}

} // namespace updraft::files
