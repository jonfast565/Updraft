#include "Heard.h"

#include "updraft/manage/LogLine.h"
#include "updraft/manage/Machine.h"

#include <doctest/doctest.h>

#include <cmath>
#include <cstring>

using namespace updraft;
using namespace updraft::manage;

Machine::Sink Heard::sink()
{
    return
    {
        [this](LogLine l)
        {
            lines.push_back(std::move(l));
        },
        [] {},
        [this](const std::string& code)
        {
            past.push_back(code);
            before = lines.size();
        },
        [this]
        {
            return stop.load();
        },
        [this]
        {
            return enoughAt > 0 && reached.size() >= enoughAt;
        },
        [this](std::int64_t ms)
        {
            reached.push_back(ms);
        }
    };
}
