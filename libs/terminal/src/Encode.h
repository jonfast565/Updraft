// +--------------------------------------------------------------------------------------------------+
// | File:        Encode.h                                                                            |
// | Description: Writes each kind of terminal message as bytes.                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Kind.h"
#include "updraft/sealed/ByteWriter.h"
#include "updraft/terminal/Messages.h"

namespace updraft::terminal
{

struct Encode
{
    using M = Messages;

    static std::string size(Kind k, int cols, int rows)
    {
        return sealed::ByteWriter(k).u16(std::uint16_t(cols)).u16(std::uint16_t(rows)).take();
    }

    std::string operator()(const M::Ready& m) const { return size(kReady, m.cols, m.rows); }

    std::string operator()(const M::Resize& m) const { return size(kResize, m.cols, m.rows); }

    std::string operator()(const M::Input& m) const { return sealed::ByteWriter(kInput).raw(m.data).take(); }

    std::string operator()(const M::Ping& m) const { return sealed::ByteWriter(kPing).u64(m.stamp).take(); }

    std::string operator()(const M::Welcome& m) const
    {
        return sealed::ByteWriter(kWelcome).u32(m.seconds).text(m.account).text(m.shell).take();
    }

    std::string operator()(const M::Output& m) const { return sealed::ByteWriter(kOutput).raw(m.data).take(); }

    std::string operator()(const M::Pong& m) const { return sealed::ByteWriter(kPong).u64(m.stamp).take(); }

    std::string operator()(const M::Exit& m) const
    {
        return sealed::ByteWriter(kExit).u32(std::uint32_t(m.code)).take();
    }

    std::string operator()(const M::Ack& m) const { return sealed::ByteWriter(kAck).u64(m.total).take(); }

    std::string operator()(const M::Bye& m) const { return sealed::ByteWriter(kBye).text(m.reason).take(); }
};

} // namespace updraft::terminal
