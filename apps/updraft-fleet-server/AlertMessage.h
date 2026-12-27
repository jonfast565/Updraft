// +--------------------------------------------------------------------------------------------------+
// | File:        AlertMessage.h                                                                      |
// | Description: One message about everything that is new for a receiver: so a failure of the        |
// |              network is one mail, not one per machine.                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "AlertStore.h"
#include "updraft/base/Json.h"
#include "updraft/base/JsonParseOptions.h"
#include "updraft/mail/Message.h"

#include <functional>
#include <string>
#include <vector>

// One message about everything that is new for a receiver: so a failure of the network is one mail, not one per
// machine.
class AlertMessage
{
public:
    struct Line
    {
        AlertStore::Alert alert;
        std::string title;
        std::string machine;
    }; // as a person reads them

    AlertMessage(std::vector<Line> lines, std::size_t open)
        : m_lines(std::move(lines)),
          m_open(open)
    {}

    updraft::mail::Message mail(const updraft::fleet::AlertSettings& s, updraft::base::TimePoint now) const;
    std::string body(updraft::base::TimePoint now) const; // JSON, for a webhook
    static updraft::mail::Message trial(const updraft::fleet::AlertSettings& s, updraft::base::TimePoint now);
    static std::string trialBody(updraft::base::TimePoint now);
    static std::string clock(const std::string& iso); // "2026-12-25 14:05", the server's own time

private:
    static constexpr std::size_t kMostLines = 100;
    std::string subject() const;
    std::string section(const char* heading, bool ended) const;
    static updraft::mail::Message to(const updraft::fleet::AlertSettings& s, updraft::base::TimePoint now);

    std::vector<Line> m_lines;
    std::size_t m_open;
};
