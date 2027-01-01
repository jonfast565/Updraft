// +--------------------------------------------------------------------------------------------------+
// | File:        FindBench.h                                                                         |
// | Description: A fleet server that answers who looks for it on this computer.                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "OldBench.h"
#include "support/Fetch.h"
#include "updraft/discover/Answer.h"
#include "updraft/discover/FleetPapers.h"
#include "updraft/discover_net/Seeker.h"

namespace updraft::test
{

// A fleet server that answers who looks for it on this computer.
struct FindBench : OldBench
{
    std::uint16_t findPort = 0;
    std::string oldBind; // where old systems reach it, when not at the same address

    FindBench()
    {
        s->stop();
        open();
    }

    void open(const std::string& bind = "127.0.0.1", const std::string& url = {})
    {
        s = std::make_unique<AccountsServer>(tokens);
        s->answersCodes = true;
        s->options().updates.folder = updates;
        s->options().rootFile = rootFile;
        s->options().approver = { approveAs, keys };
        s->options().oldClientsPort = 0;
        s->options().find.on = true;
        s->options().find.port = findPort;
        s->options().updates.bind = oldBind;
        s->options().find.url = url;
        s->options().http.bindAddress = bind;
        s->start();
        REQUIRE_MESSAGE(s->server().findProblem().empty(), s->server().findProblem());
        REQUIRE(s->server().findPort() > 0);
    }

    std::vector<discover::Answer> ask(const discover::Question& question, int ms = 5000) const
    {
        discover::Seeker::Options options;
        options.port = std::uint16_t(s->server().findPort());
        options.wait = std::chrono::milliseconds(ms);
        options.onlySelf = true;

        const auto first = [](const discover::Answer&)
        {
            return true;
        };

        return discover::Seeker(options).ask(question, first);
    }

    EnrollCode codeFor(const std::string& root, bool old = false)
    {
        const auto made = *EnrollCode::from(Crypto::randomBytes(EnrollCode::kHalf), sam);
        const auto answer =
            post("/admin/enrollment/codes", Json()
                                                .set("hash", made.hash())
                                                .set("uses", 1)
                                                .set("old", old)
                                                .set("until", Time::toIso(Time::now() + std::chrono::hours(24)))
                                                .set("root", EnrollCode::rootCheck(made.secret(), root)));

        REQUIRE_MESSAGE(answer.status == 200, answer.text);
        return made;
    }

    static std::optional<discover::FleetPapers> papers(const std::string& door, const std::string& hash)
    {
        io::HttpRequest request;
        request.method = "POST";
        request.url = door + discover::FleetPapers::kPath;
        request.body = Json().set("code", hash).dump();

        request.setHeader("Content-Type", "application/json");
        request.setHeader("Authorization", "none");

        const auto answer = Fetch::run(std::move(request));

        return answer.status == 200 ? discover::FleetPapers::read(Json::parse(answer.body).value_or(Json()))
                                    : std::nullopt;
    }

    std::string local(int port) const { return "http://127.0.0.1:" + std::to_string(port); }
};

} // namespace updraft::test
