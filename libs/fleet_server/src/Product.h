// +--------------------------------------------------------------------------------------------------+
// | File:        Product.h                                                                           |
// | Description: One product as a machine's report describes it: version, channel, install mode and  |
// |              why it waits.                                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"

#include <algorithm>
#include <array>

struct Product
{
    template <std::size_t N>
    static bool oneOf(const std::string& s, const std::array<const char*, N>& set)
    {
        return std::ranges::find(set, s) != set.end();
    }

    static constexpr std::array<const char*, 7> kReasons =
    {
        "approval", "window", "scheduled", "rollout", "next", "attended", "in-use"
    };

    static constexpr std::array<const char*, 3> kModes = { "auto", "ask", "download-only" };

    std::string product;
    std::string installed;
    std::string channel;
    std::string mode;
    std::string ready;
    std::string reason;
    std::string at;
    std::string delivery;

    static std::optional<Product> of(const updraft::base::Json& p);
};
