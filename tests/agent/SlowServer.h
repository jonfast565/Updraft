// +--------------------------------------------------------------------------------------------------+
// | File:        SlowServer.h                                                                        |
// | Description: Answers the fleet server's address when the test says so, and nothing else at all.  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Fs.h"
#include "updraft/io/HttpCall.h"
#include "updraft/io/HttpClient.h"

#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>

using namespace updraft;

// Answers the fleet server's address when the test says so, and nothing else at all.
class SlowServer : public io::HttpClient
{
public:
    static std::string read(const std::string& file) { return base::Fs::readFile(file, 1 << 21).value_or("(none)"); }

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

    std::shared_ptr<io::HttpCall> send(io::HttpRequest r, Handlers h) override;

    void answer()
    {
        const Handlers handlers = open.back();

        handlers.onResponse({ 200, {}, {} });
        handlers.onData("{}");
        handlers.onDone(nullptr);
    }
};
