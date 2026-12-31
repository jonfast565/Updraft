// +--------------------------------------------------------------------------------------------------+
// | File:        Choices.h                                                                           |
// | Description: What a person decided about a product: paused, skipped, later, another channel.     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Common.h"
#include "OfferFinder.h"
#include "updraft/base/Time.h"

#include <optional>
#include <string>

namespace updraft::legacy
{

// What a person decided about a product: paused, skipped, later, another channel.
class Choices
{
public:
    Choices(Common& common, OfferFinder& offerFinder);

    // A person's choices, kept until they change them.
    bool pause(bool paused, std::string* why);
    bool skip(const std::string& product, std::string* why); // the version on offer
    bool offerAgain(const std::string& product, std::string* why);
    bool later(const std::string& product, const std::string& when,
               std::string* why); // "window", or a time like 2026-12-20 02:00
    static std::optional<base::TimePoint> laterTime(const std::string& text, base::TimePoint now, std::string* why);
    bool setChannel(const std::string& product, const std::string& channel, std::string* why); // needs a check

private:
    Common& m_common;
    OfferFinder& m_offerFinder;
};

} // namespace updraft::legacy
