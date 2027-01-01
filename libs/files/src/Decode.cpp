#include "Decode.h"

#include "updraft/files/Names.h"

#include <algorithm>
#include <utility>

namespace updraft::files
{

namespace
{

constexpr std::size_t kHash = 32;
constexpr std::size_t kWho = 400;

} // namespace

template <std::size_t... I>
std::optional<Wire::Any> Decode::made(std::size_t index, std::index_sequence<I...>)
{
    std::optional<Wire::Any> out;

    ((I == index ? void(out.emplace(std::in_place_index<I>)) : void()), ...);
    return out;
}

std::optional<Wire::Any> Decode::message()
{
    const std::size_t kind = m_r.num<std::uint8_t>();
    auto any = kind == 0 ? std::nullopt : made(kind - 1, std::make_index_sequence<std::variant_size_v<Wire::Any>>());

    if (!any)
    {
        return std::nullopt;
    }

    const auto fill = [this](auto& m)
    {
        read(&m);
    };

    std::visit(fill, *any);
    return m_r.done() ? std::move(any) : std::nullopt;
}

std::string Decode::plain(std::size_t most)
{
    std::string text = m_r.text(most);

    const auto hidden = [](char c)
    {
        return static_cast<unsigned char>(c) < 0x20 || c == 0x7f;
    };

    m_r.check(std::ranges::none_of(text, hidden));
    return text;
}

std::int64_t Decode::time()
{
    const auto ms = std::int64_t(big());

    m_r.check(ms > -(std::int64_t(1) << 52) && ms < (std::int64_t(1) << 52));
    return ms;
}

std::vector<std::string> Decode::paths()
{
    const std::size_t n = m_r.num<std::uint16_t>();
    std::vector<std::string> out;

    m_r.check(n > 0 && n <= Operation::kPaths);

    for (std::size_t i = 0; i < n && m_r.more(); ++i)
    {
        out.push_back(plain(Names::kPath));
    }

    m_r.check(out.size() == n);
    return out;
}

void Decode::read(M::List* m)
{
    m->id = id();
    m->folder = plain(Names::kPath);
    m_r.check(m->folder.empty() || Names::absolute(m->folder));
}

void Decode::read(M::Measure* m)
{
    m->id = id();
    m->paths = paths();
    m_r.check(std::ranges::all_of(m->paths, Names::absolute));
}

void Decode::read(M::Add* m)
{
    m->id = id();
    m->op.kind = Operation::Kind(m_r.u8(int(Operation::Kind::Delete)));
    m->op.replace = m_r.flag();
    m->op.bytes = big();
    m->op.to = plain(Names::kPath);
    m->op.paths = paths();
    m_r.check(m->op.problem().empty());
}

void Decode::read(M::Alter* m)
{
    m->id = id();
    m->number = big();
    m->change = M::Change(m_r.u8(int(M::Change::Remove)));
}

void Decode::read(M::Welcome* m)
{
    m->seconds = id();
    m->change = m_r.flag();
    m->limited = m_r.flag();
    m->atOnce = id();
    m->system = plain(M::kCode);
}

void Decode::read(Entry* e)
{
    e->name = m_r.text(Names::kPath); // as the disk has it, whatever is in it
    e->target = m_r.text(Names::kPath);
    e->kind = Entry::Kind(m_r.u8(int(Entry::Kind::Volume)));
    e->size = big();
    e->changed = time();
    e->hidden = m_r.flag();
    e->usable = m_r.flag();
    m_r.check(!e->usable || Names::part(e->name) || Names::absolute(e->name));
}

void Decode::read(M::Entries* m)
{
    m->id = id();
    m->items = rows<Entry>();
}

void Decode::read(M::Measured* m)
{
    m->id = id();
    m->items = big();
    m->bytes = big();
}

void Decode::read(M::Done* m)
{
    m->id = id();
    m->code = plain(M::kCode);
    m->number = big();
}

void Decode::read(Listed* l)
{
    Progress& p = l->progress;

    l->number = big();
    l->kind = Operation::Kind(m_r.u8(int(Operation::Kind::Delete)));
    l->state = FileBook::State(m_r.u8(int(FileBook::State::Removed)));
    l->path = plain(Names::kPath);
    l->paths = id();
    l->to = plain(Names::kPath);
    l->by = plain(kWho);
    l->command = plain(kWho);
    l->mine = m_r.flag();
    l->code = plain(M::kCode);
    l->detail = plain(Names::kPath * 2);
    l->waitsFor = big();
    l->speed = big();
    p.counted = m_r.flag();

    for (std::uint64_t* n : { &p.bytes, &p.ofBytes, &p.items, &p.ofItems, &p.left })
    {
        *n = big();
    }

    p.now = plain(Names::kPath * 2);
    l->asked = time();
    l->changed = time();
    m_r.check(l->number > 0 && l->paths > 0 && l->paths <= Operation::kPaths);
}

void Decode::read(M::Rows* m)
{
    m->all = m_r.flag();
    m->last = m_r.flag();
    m->items = rows<Listed>();
}

void Decode::read(Item* item)
{
    item->path = plain(Names::kPath);
    item->folder = m_r.flag();
    item->size = big();
    item->changed = time();
    m_r.check(item->valid());
}

void Decode::read(M::Offer* m)
{
    m->op = big();
    m->last = m_r.flag();
    m->items = rows<Item>();
}

void Decode::read(M::Go* m)
{
    m->op = big();
    m->turn = id();
    m->item = id();
    m->at = big();
}

void Decode::read(M::Bytes* m)
{
    Piece& p = m->piece;

    m->op = big();
    m->turn = id();
    p.item = id();
    p.last = m_r.flag();
    p.code = plain(M::kCode);

    const int hash = m_r.u8(int(kHash));
    const std::string_view rest = m_r.rest();
    const bool whole = rest.size() >= std::size_t(hash) && rest.size() - std::size_t(hash) <= Piece::kMost;

    // the last one of a file that could be read has its hash, and no other one has
    m_r.check(whole && std::size_t(hash) == (p.last && p.code.empty() ? kHash : 0) && (p.last || p.code.empty()));

    if (whole)
    {
        p.sha256 = rest.substr(0, std::size_t(hash));
        p.bytes = rest.substr(std::size_t(hash));
    }
}

void Decode::read(M::Took* m)
{
    m->op = big();
    m->code = plain(M::kCode);
}

} // namespace updraft::files
