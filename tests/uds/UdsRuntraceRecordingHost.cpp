#include "UdsRuntraceRecordingHost.h"

#include "Replay.h"
#include "support/ListOps.h"
#include "support/TextOps.h"
#include "updraft/base/Text.h"
#include "updraft/uds/TraceEvent.h"

#include <doctest/doctest.h>

#include <cmath>
#include <string>
#include <vector>

using namespace updraft;
using namespace updraft::test::corpus;

void UdsRuntraceRecordingHost::trace(const uds::TraceEvent& e)
{
    const auto q = [](const std::string& s)
    {
        return s;
    };

    std::vector<std::string> changed;

    for (const auto& [k, v] : e.changed)
    {
        ::updraft::test::ListOps::append(changed, { q(k) + '=' + q(v) });
    }

    std::vector<std::string> vars;

    for (const auto& [k, v] : e.vars)
    {
        ::updraft::test::ListOps::append(vars, { q(k) + '=' + q(v) });
    }

    std::vector<std::string> args;

    for (const std::string& a : e.args)
    {
        ::updraft::test::ListOps::append(args, { q(a) });
    }

    ::updraft::test::ListOps::append(
        lines,
        {
            ::updraft::test::TextOps::args(
              ::updraft::test::TextOps::args(
                  std::string("T %1:%2 %3 %4 [%5] ok=%6 dry=%7 rows=%8..%9 err=%10 changed=[%11] vars=[%12]"),
                  {
                      q(e.file), std::to_string(e.line), q(e.kind), q(e.op),
                      ::updraft::base::Text::join(args, std::string(1, '|')), std::to_string(e.ok),
                      std::to_string(e.dryRun), std::to_string(e.journalRowsBefore), std::to_string(e.journalRowsAfter)
                  }),
              {
                  q(e.error), ::updraft::base::Text::join(changed, std::string(1, '|')),
                  ::updraft::base::Text::join(vars, std::string(1, '|'))
              })
        });
}

void UdsRuntraceRecordingHost::progress(int i, int n, const std::string& d)
{
    ::updraft::test::ListOps::append(
        lines,
        {
            ::updraft::base::Text::qtArg(
              ::updraft::base::Text::qtArg(
                  ::updraft::base::Text::qtArg(std::string("P %1/%2 %3"), std::to_string(i)), std::to_string(n)),
              d)
        });
}
