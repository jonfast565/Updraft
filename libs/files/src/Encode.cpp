#include "Encode.h"

namespace updraft::files
{

void Encode::operator()(const M::Measure& m)
{
    m_w.u32(m.id).u16(std::uint16_t(m.paths.size()));

    for (const std::string& path : m.paths)
    {
        m_w.text(path);
    }
}

void Encode::operator()(const M::Add& m)
{
    const Operation& op = m.op;

    m_w.u32(m.id)
        .u8(std::uint8_t(op.kind))
        .u8(op.replace)
        .u64(op.bytes)
        .text(op.to)
        .u16(std::uint16_t(op.paths.size()));

    for (const std::string& path : op.paths)
    {
        m_w.text(path);
    }
}

void Encode::put(const Entry& e)
{
    m_w.text(e.name).text(e.target).u8(std::uint8_t(e.kind)).u64(e.size).u64(std::uint64_t(e.changed));
    m_w.u8(e.hidden).u8(e.usable);
}

void Encode::operator()(const M::Inspected& m)
{
    const Facts& f = m.facts;

    m_w.u32(m.id);
    put(m.entry);
    m_w.text(f.owner).text(f.group).text(f.rights).u64(std::uint64_t(f.made)).u64(std::uint64_t(f.used)).u32(f.names);
}

void Encode::put(const std::vector<std::string>& paths)
{
    m_w.u16(std::uint16_t(paths.size()));

    for (const std::string& path : paths)
    {
        m_w.text(path);
    }
}

void Encode::operator()(const M::Page& m)
{
    const Look& l = m.look;

    m_w.u32(m.id).text(l.folder).text(l.text).u8(std::uint8_t(l.order)).u8(l.down).u8(l.hidden).u8(l.folders);
    m_w.u8(l.found).u8(m.fresh).u32(m.from).u16(m.count).text(m.near);
}

void Encode::operator()(const M::There& m)
{
    m_w.u32(m.id);
    put(m.paths);
}

void Encode::operator()(const M::Present& m)
{
    m_w.u32(m.id);
    put(m.paths);
}

void Encode::operator()(const M::Paged& m)
{
    m_w.u32(m.id).u32(m.total).u32(m.all).u32(m.from).u32(m.at).u16(std::uint16_t(m.items.size()));

    for (const Entry& e : m.items)
    {
        put(e);
    }
}

void Encode::put(const Listed& l)
{
    const Progress& p = l.progress;

    m_w.u64(l.number).u8(std::uint8_t(l.kind)).u8(std::uint8_t(l.state)).text(l.path).u32(l.paths).text(l.to);
    m_w.text(l.by).text(l.command).u8(l.mine).text(l.code).text(l.detail).u64(l.waitsFor).u64(l.speed);
    m_w.u8(p.counted).u64(p.bytes).u64(p.ofBytes).u64(p.items).u64(p.ofItems).u64(p.left).text(p.now);
    m_w.u64(std::uint64_t(l.asked)).u64(std::uint64_t(l.changed));
}

void Encode::operator()(const M::Rows& m)
{
    m_w.u8(m.all).u8(m.last).u16(std::uint16_t(m.items.size()));

    for (const Listed& l : m.items)
    {
        put(l);
    }
}

void Encode::operator()(const M::Offer& m)
{
    m_w.u64(m.op).u8(m.last).u16(std::uint16_t(m.items.size()));

    for (const Item& item : m.items)
    {
        m_w.text(item.path).u8(item.folder).u64(item.size).u64(std::uint64_t(item.changed));
    }
}

void Encode::operator()(const M::Bytes& m)
{
    const Piece& p = m.piece;

    m_w.u64(m.op).u32(m.turn).u32(p.item).u8(p.last).text(p.code).u8(std::uint8_t(p.sha256.size())).raw(p.sha256);
    m_w.raw(p.bytes);
}

} // namespace updraft::files
