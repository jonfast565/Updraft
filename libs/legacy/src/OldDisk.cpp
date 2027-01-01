#include "updraft/legacy/OldDisk.h"

#include "updraft/base/Text.h"
#include "updraft/files/Names.h"
#include "updraft/legacy/Computer.h"

#include <algorithm>
#include <cstdio>
#include <string_view>
#include <utility>

namespace updraft::legacy
{

using files::Entry;
using files::Names;
using Kind = Entry::Kind;
using Thing = DiskCalls::Thing;

// Read from its beginning to its end, mostly: going back opens it once more.
class OldDisk::OldSource : public Source
{
public:
    OldSource(const DiskCalls& calls, std::string path, const Thing& about)
        : m_calls(calls),
          m_path(std::move(path)),
          m_size(about.size),
          m_changed(about.changed)
    {}

    std::uint64_t size() const override { return m_size; }

    std::int64_t changed() const override { return m_changed; }

    bool read(std::uint64_t at, std::size_t most, std::string* out) override
    {
        std::string why;
        if (!m_in || at != m_at)
        {
            m_in = m_calls.read(m_path, at, &why);
            m_at = at;
        }

        if (!m_in)
        {
            return false;
        }

        out->resize(most);

        std::size_t have = 0;
        std::ptrdiff_t n = 1;

        while (n > 0 && have < most)
        {
            n = m_in->read(out->data() + have, most - have);
            have += n > 0 ? std::size_t(n) : 0;
        }

        out->resize(have);
        m_at += have;
        return n >= 0;
    }

private:
    const DiskCalls& m_calls;
    std::string m_path;
    std::uint64_t m_size;
    std::int64_t m_changed;
    std::unique_ptr<Stream> m_in;
    std::uint64_t m_at = 0;
};

class OldDisk::OldSink : public Sink
{
public:
    OldSink(std::unique_ptr<Stream> out, std::uint64_t size)
        : m_out(std::move(out)),
          m_size(size)
    {}

    std::uint64_t size() const override { return m_size; }

    bool write(std::string_view bytes) override
    {
        m_size += bytes.size();
        return m_out->write(bytes.data(), bytes.size());
    }

    bool close() override { return m_out->finish(); }

private:
    std::unique_ptr<Stream> m_out;
    std::uint64_t m_size;
};

OldDisk::OldDisk(Host& host, DiskCalls& calls)
    : m_host(host),
      m_calls(calls),
      m_names(host.paths().style(), host.charset())
{}

// The system's numbers for files, or the same made of the one name of each: two ways to write a path lead to one.
std::uint64_t OldDisk::number(const std::string& real) const
{
    std::uint64_t hash = 0xcbf29ce484222325;

    for (const char c : m_names.path(real).empty() ? real : Names::folded(m_names.path(real)))
    {
        hash = (hash ^ static_cast<unsigned char>(c)) * 0x100000001b3;
    }

    return hash | 1;
}

std::uint64_t OldDisk::volume(const std::string& native) const
{
    const base::PathBuilder& paths = m_host.paths().builder();
    std::string top = native;

    for (std::string next = paths.folderOf(top); !next.empty() && next != top; next = paths.folderOf(top))
    {
        top = next;
    }

    while (top.size() > 1 && top.back() == paths.separator())
    {
        top.pop_back();
    }

    return number(top);
}

std::string OldDisk::real(const std::string& native) const
{
    std::string out = m_host.realPath(native);

    while (out.size() > 1 && out.back() == m_host.paths().builder().separator())
    {
        out.pop_back();
    }

    return out;
}

Entry OldDisk::entry(const Thing& thing, const std::string& folder) const
{
    Entry e;

    e.name = m_names.name(thing.name);
    e.target = thing.target.empty() ? std::string() : m_names.path(thing.target);
    e.kind = thing.kind;
    e.size = thing.kind == Kind::File ? thing.size : 0;
    e.changed = thing.changed;
    e.hidden = thing.hidden;
    e.usable = m_names.survives(thing.name);
    e.id = thing.id;

    if (!e.id.known())
    {
        const char separator = m_host.paths().builder().separator();
        const std::string whole = (folder.ends_with(separator) ? folder : folder + separator) +
                                  (thing.same.empty() ? thing.name : thing.same);

        e.id = { volume(whole), number(whole) };
    }

    if (!e.usable)
    {
        e.name = base::Text::sanitizeUtf8(e.name);
    }

    return e;
}

std::vector<Entry> OldDisk::roots() const
{
    std::vector<Entry> out;

    for (const Thing& one : m_calls.disks())
    {
        Entry e;
        e.name = m_names.top(one.name);
        e.kind = Kind::Volume;
        e.size = one.size;

        out.push_back(std::move(e));
    }

    return out;
}

// A link on the way there counts, where the system has any: others could have put it there.
std::string OldDisk::reached(const std::string& path, std::string* native) const
{
    *native = m_names.native(path);

    if (native->empty())
    {
        return "gone";
    }

    Computer* computer = m_host.computer();

    return computer && computer->misled(*native, false) ? "link" : "";
}

std::string OldDisk::newName(const std::string& path, std::string* native) const
{
    const std::string folder = m_names.native(Names::folderOf(path));
    if (!m_names.possible(Names::last(path), !folder.empty() && m_calls.shortNames(folder)))
    {
        return "name";
    }

    return reached(path, native);
}

std::string OldDisk::list(const std::string& folder, std::vector<Entry>* out, const Sieve& sieve) const
{
    std::string native;

    if (const std::string why = reached(folder, &native); !why.empty())
    {
        return why;
    }

    Thing itself;

    if (const std::string why = m_calls.look(native, &itself); !why.empty())
    {
        return why;
    }

    if (itself.kind != Kind::Folder && itself.kind != Kind::Volume)
    {
        return itself.kind == Kind::Link ? "link" : "not-folder";
    }

    const std::string base = real(native);

    const auto each = [&](const Thing& thing)
    {
        Entry e = entry(thing, base);
        const Take take = sieve ? sieve(e) : Take::Keep;

        if (take == Take::Keep)
        {
            out->push_back(std::move(e));
        }

        return take != Take::Stop;
    };

    return m_calls.walk(native, each);
}

std::string OldDisk::look(const std::string& path, Entry* out) const
{
    std::string native;
    Thing thing;

    std::string why = reached(path, &native);
    if (why = why.empty() ? m_calls.look(native, &thing) : why; !why.empty())
    {
        return why;
    }

    const std::string whole = real(native);

    *out = entry(thing, {});
    out->name = Names::last(path);
    out->usable = true;
    out->kind = thing.kind == Kind::Volume ? Kind::Folder : thing.kind;
    out->id = thing.id.known() ? thing.id : Entry::Id{ volume(whole), number(whole) };

    return {};
}

std::string OldDisk::inspect(const std::string& path, Entry* out, files::Facts* facts) const
{
    std::string why = look(path, out);

    facts->rights = why.empty() ? m_calls.rights(m_names.native(path)) : std::string();
    return why;
}

std::vector<Entry::Id> OldDisk::way(const std::string& path) const
{
    std::vector<Entry::Id> out;

    for (std::string at = path; !at.empty(); at = Names::folderOf(at))
    {
        Entry e;
        if (look(at, &e).empty())
        {
            out.insert(out.begin(), e.id);
        }
    }

    return out;
}

std::unique_ptr<files::Disk::Source> OldDisk::open(const std::string& path, std::string* why) const
{
    std::string native;
    Thing thing;

    *why = reached(path, &native);
    *why = why->empty() ? m_calls.look(native, &thing) : *why;

    if (why->empty() && thing.kind != Kind::File)
    {
        *why = thing.kind == Kind::Link ? "link" : "special";
    }

    if (!why->empty())
    {
        return nullptr;
    }

    // opened once to know that it can be
    if (!m_calls.read(native, 0, why))
    {
        *why = why->empty() ? "failed" : *why;

        return nullptr;
    }

    return std::make_unique<OldSource>(m_calls, native, thing);
}

std::unique_ptr<files::Disk::Sink> OldDisk::fill(const std::string& path, bool goOn, std::string* why)
{
    std::string native;
    Thing there;

    if (*why = reached(path, &native); !why->empty())
    {
        return nullptr;
    }

    const bool exists = m_calls.look(native, &there).empty();

    if (exists && (!goOn || there.kind != Kind::File))
    {
        if (*why = m_calls.remove(native); !why->empty())
        {
            return nullptr;
        }
    }

    auto out = m_calls.append(native, why);

    if (!out)
    {
        *why = why->empty() ? "failed" : *why;

        return nullptr;
    }

    return std::make_unique<OldSink>(std::move(out), exists && goOn && there.kind == Kind::File ? there.size : 0);
}

std::string OldDisk::place(const std::string& filled, const std::string& target, bool wrapped)
{
    if (!wrapped)
    {
        return m_calls.rename(filled, target);
    }

    if (!m_host.computer()->copy(filled, target, true).value_or(false))
    {
        m_calls.remove(target);
        return "failed";
    }

    m_calls.remove(filled);
    return {};
}

// These systems put nothing in the place of something: the old one goes aside first, and comes back when it fails.
std::string OldDisk::settle(const std::string& filled, const std::string& path, bool replace, std::int64_t changed,
                            const std::string& like)
{
    std::string from;
    std::string to;

    std::string barred = reached(filled, &from);
    if (barred = barred.empty() ? newName(path, &to) : barred; !barred.empty())
    {
        return barred;
    }

    Computer* computer = m_host.computer();
    const std::string name = Names::last(path);
    const std::string plain = like.empty() && name.ends_with(Names::kWrapped) && computer
                                  ? computer->nameFor(from, m_names.nativeName(name))
                                  : m_names.nativeName(name);
    Thing model;
    const bool wrapped = like.empty() ? plain != m_names.nativeName(name)
                                      : m_calls.look(m_names.native(like), &model).empty() && model.wrapped;

    to = wrapped && like.empty() ? m_names.native(Names::join(Names::folderOf(path), m_names.name(plain))) : to;

    Thing there;
    const bool exists = m_calls.look(to, &there).empty();

    if (exists && (!replace || there.kind != Kind::File))
    {
        return "exists";
    }

    const std::string aside = m_names.native(Names::join(Names::folderOf(path), unfinished(0, 0)));

    if (exists)
    {
        m_calls.remove(aside); // from a time when the computer went off in the middle

        if (const std::string why = m_calls.rename(to, aside); !why.empty())
        {
            return why;
        }
    }

    const std::string why = place(from, to, wrapped);
    if (!why.empty())
    {
        if (exists)
        {
            m_calls.rename(aside, to);
        }

        return why;
    }

    if (exists || !like.empty())
    {
        m_calls.adopt(exists ? aside : m_names.native(like), to);
    }
    else
    {
        m_calls.open(to);
    }

    if (exists)
    {
        m_calls.remove(aside);
    }

    if (changed > 0)
    {
        m_calls.date(to, changed);
    }

    return {};
}

std::string OldDisk::makeFolder(const std::string& path)
{
    std::string native;
    Thing there;

    if (const std::string why = newName(path, &native); !why.empty())
    {
        return why;
    }

    return m_calls.look(native, &there).empty() ? "exists" : m_calls.makeFolder(native);
}

std::string OldDisk::rename(const std::string& from, const std::string& to)
{
    std::string before;
    std::string after;
    Thing there;

    if (const std::string why = reached(from, &before); !why.empty())
    {
        return why;
    }

    if (const std::string why = newName(to, &after); !why.empty())
    {
        return why;
    }

    // "readme" to "ReadMe" is no other file
    const bool respelled = Names::folded(from) == Names::folded(to);

    return !respelled && m_calls.look(after, &there).empty() ? "exists" : m_calls.rename(before, after);
}

std::string OldDisk::remove(const std::string& path)
{
    std::string native;
    const std::string why = reached(path, &native);

    return why.empty() ? m_calls.remove(native) : why;
}

std::int64_t OldDisk::freeBytes(const std::string& path) const
{
    const std::string native = m_names.native(path);

    return native.empty() ? -1 : m_calls.freeBytes(native);
}

// One that DOS can have, too: operations follow each other here, so these are never in each other's way.
std::string OldDisk::unfinished(std::uint64_t number, std::size_t item) const
{
    char name[16];

    std::snprintf(name, sizeof name, "UP%03X%03X.PRT", unsigned(number & 0xfff), unsigned(item & 0xfff));
    return name;
}

std::string OldDisk::wrapping(const std::string& path) const
{
    Thing thing;
    const std::string native = m_names.native(path);

    return !native.empty() && m_calls.look(native, &thing).empty() && thing.wrapped ? std::string(Names::kWrapped)
                                                                                    : std::string();
}

std::vector<std::string> OldDisk::fixed() const
{
    std::vector<std::string> out;

    for (const std::string& folder : m_calls.fixed())
    {
        out.push_back(m_names.path(folder));
    }

    for (const Thing& disk : m_calls.disks())
    {
        out.push_back(m_names.top(disk.name));
    }

    return out;
}

} // namespace updraft::legacy
