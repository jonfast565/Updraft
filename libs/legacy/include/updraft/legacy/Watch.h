// +--------------------------------------------------------------------------------------------------+
// | File:        Watch.h                                                                             |
// | Description: When a client that stays open checks by itself: every hour, and as soon as its      |
// |              fleet server has something for it, which it is asked every few seconds              |
// |              (report.live).                                                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/Export.h"
#include "updraft/legacy/Waiting.h"

#include <cstdint>
#include <functional>
#include <string>

namespace updraft::legacy
{

class Cli;
class Host;

// When a client that stays open checks by itself: every hour, and as soon as its fleet server has something for it,
// which it is asked every few seconds (report.live). A slow computer and a server that is away are asked less often.
class UPDRAFT_LEGACY_EXPORT Watch
{
public:
    static constexpr std::int64_t kOften = 2; // seconds
    static constexpr std::int64_t kSeldom = 5 * 60;
    static constexpr std::int64_t kHour = 60 * 60;

    Watch(Host& host, Cli& cli)
        : m_host(host),
          m_cli(cli)
    {}

    // Whether it is time to check; asks the server when that is due. `goesOn` is called many times a second while it
    // waits for the answer, and false gives up, for somebody who wants to do something here.
    bool wants(const std::function<bool()>& goesOn = {});
    void checked(); // a check has run, whoever asked for it

    static std::int64_t pauseAfter(const Waiting& waiting); // seconds until the next question

    bool isOff() const; // nothing to wait for: no server to ask, or the settings say not to, and nothing planned

    // What led to the last check, for a program that ends with each: the next one goes on from there.
    std::string told() const;
    void goOnFrom(const std::string& told);

private:
    static constexpr std::int64_t kPatience = 5;  // for an answer
    static constexpr std::int64_t kSlower = 20;   // times what a signature takes: a twentieth of its time at most
    static constexpr std::int64_t kRepeated = 60; // what a check did not settle is no reason for the next one at once

    bool asks(const std::function<bool()>& goesOn);
    bool isNews(const std::string& what, std::int64_t now);

    Host& m_host;
    Cli& m_cli;
    std::int64_t now(); // some systems' clocks start again after weeks

    bool m_off = false; // until the settings are read again
    std::int64_t m_last = 0;
    std::int64_t m_nextCheck = 0;
    std::int64_t m_nextAsk = 0;
    std::int64_t m_pause = kOften;
    std::string m_told; // what was waiting when it last led to a check
    std::int64_t m_tellAgain = 0;
    std::int64_t m_repeat = kRepeated;
};

} // namespace updraft::legacy
