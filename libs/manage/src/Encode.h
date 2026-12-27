// +--------------------------------------------------------------------------------------------------+
// | File:        Encode.h                                                                            |
// | Description: Writes each kind of management message as bytes.                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Kind.h"
#include "updraft/manage/Messages.h"
#include "updraft/sealed/ByteWriter.h"

namespace updraft::manage
{

struct Encode
{
    using M = Messages;

    template <class T>
    static std::uint8_t of(T e)
    {
        return std::uint8_t(e);
    }

    static void put(sealed::ByteWriter& w, const Service& s)
    {
        w.text(s.name).text(s.title).u8(of(s.state)).u8(of(s.atStart)).u64(s.pid).text(s.fixed);
    }

    static void put(sealed::ByteWriter& w, const Process& p);

    static void put(sealed::ByteWriter& w, const LogLine& l)
    {
        w.u64(std::uint64_t(l.ms)).u8(of(l.level)).text(l.source).text(l.text);
    }

    static void put(sealed::ByteWriter& w, const std::string& s) { w.text(s); }

    template <class T>
    static std::string rows(sealed::ByteWriter w, const std::vector<T>& items)
    {
        w.u16(std::uint16_t(items.size()));

        for (const T& i : items)
        {
            put(w, i);
        }

        return w.take();
    }

    static std::string plain(Kind k) { return sealed::ByteWriter(k).take(); }

    std::string operator()(const M::Ready&) const { return plain(kReady); }

    std::string operator()(const M::Ping& m) const { return sealed::ByteWriter(kPing).u64(m.stamp).take(); }

    std::string operator()(const M::List& m) const { return sealed::ByteWriter(kList).u32(m.id).u8(of(m.what)).take(); }

    std::string operator()(const M::Act& m) const
    {
        return sealed::ByteWriter(kAct).u32(m.id).u8(of(m.op)).text(m.name).take();
    }

    std::string operator()(const M::End& m) const
    {
        return sealed::ByteWriter(kEnd).u32(m.id).u64(m.pid).u64(m.started).u8(m.force).take();
    }

    std::string operator()(const M::ReadLog& m) const;

    std::string operator()(const M::StopLog&) const { return plain(kStopLog); }

    std::string operator()(const M::Ack& m) const { return sealed::ByteWriter(kAck).u64(m.total).take(); }

    std::string operator()(const M::Welcome& m) const
    {
        return sealed::ByteWriter(kWelcome).u32(m.seconds).u8(m.control).text(m.system).take();
    }

    std::string operator()(const M::Services& m) const
    {
        return rows(sealed::ByteWriter(kServices).u32(m.id), m.items);
    }

    std::string operator()(const M::Processes& m) const
    {
        return rows(sealed::ByteWriter(kProcesses).u32(m.id).u64(m.ms).u32(m.cores), m.items);
    }

    std::string operator()(const M::Sources& m) const { return rows(sealed::ByteWriter(kSources).u32(m.id), m.items); }

    std::string operator()(const M::Lines& m) const
    {
        return rows(sealed::ByteWriter(kLines).u32(m.id).u32(m.left), m.items);
    }

    std::string operator()(const M::Done& m) const { return sealed::ByteWriter(kDone).u32(m.id).text(m.code).take(); }

    std::string operator()(const M::Pong& m) const { return sealed::ByteWriter(kPong).u64(m.stamp).take(); }

    std::string operator()(const M::Bye& m) const { return sealed::ByteWriter(kBye).text(m.reason).take(); }

    std::string operator()(const M::Progress& m) const
    {
        return sealed::ByteWriter(kProgress).u32(m.id).u64(m.ms).u16(m.share).take();
    }

    std::string operator()(const M::FinishLog& m) const { return sealed::ByteWriter(kFinishLog).u32(m.id).take(); }
};

} // namespace updraft::manage
