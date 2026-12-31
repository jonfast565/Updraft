// +--------------------------------------------------------------------------------------------------+
// | File:        OldPc.h                                                                             |
// | Description: A pretend old computer running the real client command line against the server,     |
// |              recording the bytes of each connection.                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "../legacy/FakeMachine.h"
#include "../legacy/SocketStream.h"
#include "OldBench.h"
#include "updraft/legacy/Cli.h"

#include <string>
#include <vector>

namespace updraft::test
{

using base::Crypto;
using base::Fs;
using base::Json;
using base::Time;
using legacy::Cli;

struct OldPc
{
    FakeMachine m;
    // `line`: all that went over the network
    std::string folder;
    std::string line;
    int code = -1;
    std::string output;
    std::string error;
    legacy::View view;
    std::vector<std::string> sent; // each connection's bytes, both ways

    OldPc(OldBench& b, const std::string& name, const std::string& enrollCode, Json more = Json::Object{})
        : folder(b.dir.path() + "/" + name)
    {
        m.name = name;
        m.time = Time::now();

        m.onConnect = [this](const std::string& server, int port, std::string* why)
        {
            const auto goesOn = [this]
            {
                return m.goesOn();
            };

            return SocketStream::to(server, port, why, &line, goesOn);
        };

        REQUIRE(Fs::makeDirs(folder));
        more.set("root_certificate", Crypto::toBase64(b.fleet.root.front().der()))
            .set("source", Json().set("url", b.url() + "/updates"));
        more.set("report", Json().set("url", b.url()).set("telemetry", true).set("commands", true));

        if (!enrollCode.empty())
        {
            more.set("enroll_code", enrollCode);
        }

        REQUIRE(Fs::writeFileAtomic(folder + "/config.jsn", more.dump()));
    }

    int run(const std::vector<std::string>& args = { "check" })
    {
        Cli cli(m, folder);

        code = cli.run(args);
        output = cli.output();
        error = cli.error();
        view = cli.view();
        m.time += std::chrono::seconds(2);
        m.uptime += 2;
        return code;
    }

    std::string fact(const std::string& name) const
    {
        for (const auto& [n, v] : view.facts)
        {
            if (n == name)
            {
                return v;
            }
        }

        return {};
    }

    Json state() const
    {
        return Json::parse(Fs::readFile(folder + "/state.jsn", 1 << 22).value_or("")).value_or(Json());
    }

    std::string config() const { return Fs::readFile(folder + "/config.jsn", 1 << 20).value_or(""); }
};

} // namespace updraft::test
