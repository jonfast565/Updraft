#include "FileShelf.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/base/TrustedPath.h"
#include "updraft/files/Parcel.h"
#include "updraft/fleet/FileJob.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <vector>

using updraft::base::Crypto;
using updraft::base::Fs;
using updraft::base::Json;
using updraft::base::Text;
using updraft::base::Time;
using updraft::files::Parcel;
using updraft::fleet::FileJob;

bool FileShelf::Options::limitFrom(const std::string& gib, Options* o)
{
    std::int64_t n = 0;

    if (!Text::toInt64(gib, &n) || n < 1 || n > 1024 * 1024)
    {
        return false;
    }

    o->limit = n << 30;
    return true;
}

bool FileShelf::createTable(std::string* err) const
{
    const bool ok =
        m_db.execute("CREATE TABLE IF NOT EXISTS file_parcels (name TEXT PRIMARY KEY, command TEXT NOT NULL, "
                     "machine TEXT NOT NULL, account TEXT NOT NULL, size BIGINT NOT NULL, letter TEXT NOT NULL, "
                     "touched TEXT NOT NULL)") &&
        m_db.execute("CREATE INDEX IF NOT EXISTS idx_file_parcels_command ON file_parcels(command)");

    if (!ok && err)
    {
        *err = m_db.lastError();
    }

    return ok;
}

bool FileShelf::open(const Options& o, std::string* err)
{
    m_opt = o;

    if (!on())
    {
        return true;
    }

    if (!Fs::makeDirs(m_opt.folder, err))
    {
        return false;
    }

    updraft::base::TrustedPath::restrictToOwner(m_opt.folder, nullptr);
    return true;
}

std::string FileShelf::nameOf(const std::string& command, const std::string& machine)
{
    return Crypto::sha256Hex("back\n" + command + "\n" + machine).substr(0, FileJob::kParcelName);
}

std::optional<FileShelf::Row> FileShelf::row(const std::string& name) const
{
    const auto rows = m_db.query(
        "SELECT name, command, machine, account, size, letter, touched FROM file_parcels WHERE name = ?", { name });

    if (!rows || rows->empty())
    {
        return std::nullopt;
    }

    const auto& r = rows->front();
    return Row
    {
        r.text(0),
        r.text(1),
        r.text(2),
        r.text(3),
        std::uint64_t(r.integer(4)),
        r.text(5),
        r.text(6)
    };
}

std::uint64_t FileShelf::have(const Row& row) const
{
    std::error_code ec;
    const auto there = std::filesystem::file_size(Fs::path(path(row.name)), ec);

    return ec ? 0 : there >= row.size ? Parcel::chunks(row.size) : there / Parcel::kLocked;
}

std::int64_t FileShelf::promised() const
{
    const auto rows = m_db.query("SELECT COALESCE(SUM(size), 0) FROM file_parcels");

    return rows && !rows->empty() ? rows->front().integer(0) : 0;
}

std::string FileShelf::noRoom(std::uint64_t size) const
{
    if (size > std::uint64_t(m_opt.limit) || promised() + std::int64_t(size) > m_opt.limit)
    {
        return "There is no room for it: the server keeps " + Text::bytesIec(double(m_opt.limit)) +
               " of files for machines, for up to 7 days.";
    }

    return Fs::freeBytes(m_opt.folder) - std::int64_t(size) < m_opt.keepFree
               ? "There is no room for it on the server's disk."
               : "";
}

FileShelf::Answer FileShelf::make(const Row& wanted, TimePoint now) const
{
    if (!on())
    {
        return { 409, 0, "This server keeps no files for machines (--files-dir)." };
    }

    if (!Parcel::possible(wanted.size))
    {
        return { 400, 0, "no parcel has this size" };
    }

    if (const auto known = row(wanted.name))
    {
        if (known->account != wanted.account || known->command != wanted.command)
        {
            return { 409, 0, "there is another parcel of this name" };
        }

        if (known->size == wanted.size && known->letter == wanted.letter)
        {
            touch(*known, now);
            return { 200, have(*known), {} };
        }

        remove(wanted.name); // other files than before
    }

    if (std::string why = noRoom(wanted.size); !why.empty())
    {
        return { 507, 0, std::move(why) };
    }

    const bool stored = m_db.execute(
        "INSERT INTO file_parcels(name, command, machine, account, size, letter, touched) VALUES (?,?,?,?,?,?,?)",
        {
            wanted.name, wanted.command, wanted.machine, wanted.account, std::int64_t(wanted.size), wanted.letter,
            Time::toIso(now)
        });

    return stored ? Answer{} : Answer{ 500, 0, m_db.lastError() };
}

FileShelf::Answer FileShelf::begin(const std::string& name, std::uint64_t size, const std::string& account,
                                   TimePoint now) const
{
    if (!FileJob::validParcel(name))
    {
        return { 400, 0, "a parcel's name has 32 hexadecimal digits" };
    }

    if (const auto known = row(name); known && !known->command.empty())
    {
        return { 409, 0, "a command already names this parcel" };
    }

    return make({ name, {}, {}, account, size, {}, {} }, now);
}

FileShelf::Answer FileShelf::beginBack(const std::string& command, const std::string& machine, std::uint64_t size,
                                       const std::string& letter, TimePoint now) const
{
    if (letter.empty() || letter.size() > kMaxLetter)
    {
        return { 400, 0, "the letter with the key is missing" };
    }

    return make({ nameOf(command, machine), command, machine, {}, size, letter, {} }, now);
}

FileShelf::Answer FileShelf::put(const std::string& name, const std::string& account, std::uint64_t chunk,
                                 std::string_view bytes, TimePoint now) const
{
    const auto known = row(name);

    if (!known || known->account != account || !known->machine.empty())
    {
        return { 404, 0, "There is no such parcel. Begin it again." };
    }

    return add(*known, chunk, bytes, now);
}

FileShelf::Answer FileShelf::putBack(const std::string& command, const std::string& machine, std::uint64_t chunk,
                                     std::string_view bytes, TimePoint now) const
{
    const auto known = row(nameOf(command, machine));

    return known ? add(*known, chunk, bytes, now) : Answer{ 404, 0, "begin it first" };
}

FileShelf::Answer FileShelf::add(const Row& row, std::uint64_t chunk, std::string_view bytes, TimePoint now) const
{
    const std::uint64_t there = have(row);

    if (chunk != there)
    {
        return { 409, there, "wrong place" };
    }

    const std::uint64_t at = chunk * Parcel::kLocked;

    const std::uint64_t left = row.size > at ? row.size - at : 0;
    const bool whole = bytes.size() % Parcel::kLocked == 0 || bytes.size() == left;
    if (bytes.empty() || bytes.size() > left || !whole)
    {
        return { 400, there, "expected whole chunks of the parcel" };
    }

    const auto file = Fs::path(path(row.name));
    std::error_code ec;

    if (std::filesystem::exists(file, ec))
    {
        std::filesystem::resize_file(file, at, ec); // a part that broke off goes
    }

    std::ofstream out(file, std::ios::binary | std::ios::app);

    out.write(bytes.data(), std::streamsize(bytes.size()));
    out.close();

    if (ec || !out)
    {
        return { 507, have(row), "The server could not write it to its disk." };
    }

    touch(row, now);
    return { 200, have(row), {} };
}

FileShelf::Answer FileShelf::drop(const std::string& name, const std::string& account) const
{
    const auto known = row(name);
    if (!known || known->account != account || !known->command.empty())
    {
        return { 404, 0, "There is no such parcel." };
    }

    remove(name);
    return {};
}

FileShelf::Answer FileShelf::get(const std::string& name, std::uint64_t chunk, std::uint64_t count, std::string* bytes,
                                 TimePoint now) const
{
    const auto known = row(name);

    if (!known)
    {
        return { 404, 0, "the files are no longer here" };
    }

    const std::uint64_t there = have(*known);

    if (count == 0 || chunk >= Parcel::chunks(known->size) || count > Parcel::chunks(known->size) - chunk)
    {
        return { 400, there, "the parcel has no such chunks" };
    }

    if (chunk + count > there)
    {
        return { 409, there, "not here yet" };
    }

    const std::uint64_t at = chunk * Parcel::kLocked;

    bytes->resize(std::size_t(std::min(count * Parcel::kLocked, known->size - at)));

    std::ifstream in(Fs::path(path(name)), std::ios::binary);

    in.seekg(std::streamoff(at));

    if (!in.read(bytes->data(), std::streamsize(bytes->size())))
    {
        return { 500, there, "The server could not read it from its disk." };
    }

    touch(*known, now);
    return { 200, there, {} };
}

std::string FileShelf::problem(const std::string& name, std::uint64_t size) const
{
    if (!on())
    {
        return "This server keeps no files for machines (--files-dir).";
    }

    if (name.empty())
    {
        return {};
    }

    const auto known = row(name);

    if (!known || known->size != size || !known->machine.empty())
    {
        return "the files of this command are not here: send them first";
    }

    return have(*known) == Parcel::chunks(size) ? "" : "not all of the files of this command have arrived";
}

void FileShelf::take(const std::string& name, const std::string& command, TimePoint now) const
{
    m_db.execute("UPDATE file_parcels SET command = ?, touched = ? WHERE name = ? AND command = ''",
                 { command, Time::toIso(now), name });
}

Json FileShelf::back(const std::string& command) const
{
    Json out = Json::Array{};

    const auto rows = m_db.query(
        "SELECT name, machine, size, letter FROM file_parcels WHERE command = ? AND machine <> '' ORDER BY machine",
        { command });
    for (const updraft::db::Row& r : rows ? *rows : updraft::db::Rows{})
    {
        Row one;

        one.name = r.text(0);
        one.size = std::uint64_t(r.integer(2));

        const std::uint64_t there = have(one);

        out.push(Json()
                     .set("machine", r.text(1))
                     .set("size", std::int64_t(one.size))
                     .set("have", std::int64_t(there))
                     .set("ready", there == Parcel::chunks(one.size))
                     .set("letter", Crypto::toBase64(r.text(3))));
    }

    return out;
}

Json FileShelf::state() const
{
    return Json().set("on", on()).set("bytes", promised()).set("limit", m_opt.limit);
}

// Once an hour is enough: it only says that somebody still wants it.
void FileShelf::touch(const Row& row, TimePoint now) const
{
    if (row.touched < Time::toIso(now - std::chrono::hours(1)))
    {
        m_db.execute("UPDATE file_parcels SET touched = ? WHERE name = ?", { Time::toIso(now), row.name });
    }
}

void FileShelf::remove(const std::string& name) const
{
    m_db.execute("DELETE FROM file_parcels WHERE name = ?", { name });
    Fs::remove(path(name));
}

void FileShelf::tick(TimePoint now)
{
    if (!on() || now - m_swept < std::chrono::minutes(10))
    {
        return;
    }

    m_swept = now;

    const auto rows = m_db.query("SELECT name FROM file_parcels WHERE touched < ? OR (command = '' AND touched < ?)",
                                 { Time::toIso(now - kKeep), Time::toIso(now - kKeepUnused) });
    for (const updraft::db::Row& r : rows ? *rows : updraft::db::Rows{})
    {
        remove(r.text(0));
    }

    removeStrays();
}

// Of another database, or of a row that is gone. Only what has a parcel's name is ours.
void FileShelf::removeStrays() const
{
    std::error_code ec;
    std::vector<std::string> strays;

    for (const auto& one : std::filesystem::directory_iterator(Fs::path(m_opt.folder), ec))
    {
        const std::string name = Fs::utf8(one.path().filename());
        if (FileJob::validParcel(name) && !row(name))
        {
            strays.push_back(name);
        }
    }

    for (const std::string& name : strays)
    {
        Fs::remove(path(name));
    }
}
