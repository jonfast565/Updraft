// +--------------------------------------------------------------------------------------------------+
// | File:        ResultsCommandRunner.h                                                              |
// | Description: One run: rounds until everything is in (with --wait), then the report.              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-02                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "AdminLoop.h"
#include "fleet/FleetApi.h"
#include "updraft/results/Collector.h"
#include "updraft/sealed_script/PageReader.h"

#include <chrono>
#include <cstdio>
#include <memory>

using namespace updraft;

// One run: rounds until everything is in (with --wait), then the report.
class ResultsCommandRunner
{
public:
    static constexpr int kFail = 1;

public:
    ResultsCommandRunner(const base::CommandLine& p, results::Collector::Request request, const char* groupOption,
                         std::shared_ptr<sealed_script::PageReader> reader)
        : m_p(p),
          m_groupOption(groupOption),
          m_admin(p.value("server"), FleetApi::tokenFor(p.value("server"))),
          m_collector(
              [get = m_admin.get(), reader](const std::string& path, results::Collector::Reply done)
              {
                  auto key = [path, reader, done = std::move(done)](int status, const base::Json& body)
                  {
                      done(status, reader->read(path, body));
                  };

                  get(path, std::move(key));
              },
              std::move(request),
              [reader](const std::string& command, const base::Json& envelope)
              {
                  return reader->automatic(command, envelope);
              })
    {}

    void sayBeside() { m_beside = true; } // the report to stderr, and nothing into --out

    int run(int ring);

private:
    using Clock = std::chrono::steady_clock;
    static constexpr int kEverySeconds = 2;

    void say();

    int write(int ring) const;

    const base::CommandLine& m_p;
    const char* m_groupOption;
    AdminLoop m_admin;
    results::Collector m_collector;
    std::optional<Clock::time_point> m_deadline;
    std::string m_said;
    bool m_timedOut = false;
    bool m_beside = false;
};
