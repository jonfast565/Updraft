// +--------------------------------------------------------------------------------------------------+
// | File:        Encode.h                                                                            |
// | Description: Each message begins with its place in Wire::Any, counted from 1.                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/files/Wire.h"
#include "updraft/sealed/ByteWriter.h"

namespace updraft::files
{

// Each message begins with its place in Wire::Any, counted from 1.
class Encode
{
public:
    using M = Messages;

    explicit Encode(std::size_t index)
        : m_w(std::uint8_t(index + 1))
    {}

    std::string take() { return m_w.take(); }

    void operator()(const M::Ready&) {}

    void operator()(const M::Ping& m) { m_w.u64(m.stamp); }

    void operator()(const M::Page& m);
    void operator()(const M::There& m);

    void operator()(const M::Measure& m);

    void operator()(const M::Inspect& m) { m_w.u32(m.id).text(m.path); }

    void operator()(const M::Peek& m) { m_w.u32(m.id).text(m.path).u64(m.at).u32(m.most); }

    void operator()(const M::Find& m) { m_w.u32(m.id).text(m.folder).text(m.text).u8(m.folders); }

    void operator()(const M::Add& m);

    void operator()(const M::Alter& m) { m_w.u32(m.id).u64(m.number).u8(std::uint8_t(m.change)); }

    void operator()(const M::Welcome& m) { m_w.u32(m.seconds).u8(m.change).u8(m.limited).u32(m.atOnce).text(m.system); }

    void operator()(const M::Paged& m);
    void operator()(const M::Present& m);

    void operator()(const M::Measured& m) { m_w.u32(m.id).u64(m.items).u64(m.bytes); }

    void operator()(const M::Inspected& m);

    void operator()(const M::Part& m) { m_w.u32(m.id).u64(m.at).u64(m.size).raw(m.bytes); }

    void operator()(const M::Found& m) { m_w.u32(m.id).u64(m.looked).u32(m.count); }

    void operator()(const M::Done& m) { m_w.u32(m.id).text(m.code).u64(m.number); }

    void operator()(const M::Rows& m);

    void operator()(const M::Pong& m) { m_w.u64(m.stamp); }

    void operator()(const M::Want& m) { m_w.u64(m.op); }

    void operator()(const M::Offer& m);

    void operator()(const M::Go& m) { m_w.u64(m.op).u32(m.turn).u32(m.item).u64(m.at); }

    void operator()(const M::Bytes& m);

    void operator()(const M::Took& m) { m_w.u64(m.op).text(m.code); }

    void operator()(const M::Stop& m) { m_w.u64(m.op); }

    void operator()(const M::Ack& m) { m_w.u64(m.total); }

    void operator()(const M::Bye& m) { m_w.text(m.reason); }

private:
    void put(const Entry& e);
    void put(const std::vector<std::string>& paths);
    void put(const Listed& l);

    sealed::ByteWriter m_w;
};

} // namespace updraft::files
