// +--------------------------------------------------------------------------------------------------+
// | File:        ScriptedHttp.h                                                                      |
// | Description: Answers what the test says, when it says so.                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/io/HttpCall.h"
#include "updraft/io/HttpClient.h"

#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>

using namespace updraft;

// Answers what the test says, when it says so.
class ScriptedHttp : public io::HttpClient
{
public:
    struct Call : io::HttpCall
    {
        void abort() override {}

        std::size_t available() const override { return 0; }

        std::string read(std::size_t) override { return {}; }

        bool timedOut() const override { return false; }
    };

    std::vector<io::HttpRequest> asked;
    std::vector<Handlers> open;

    std::shared_ptr<io::HttpCall> send(io::HttpRequest r, Handlers h) override
    {
        asked.push_back(std::move(r));
        open.push_back(std::move(h));
        return std::make_shared<Call>();
    }

    void answer(int status, const std::string& body = {});
};
