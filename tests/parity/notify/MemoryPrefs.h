// +--------------------------------------------------------------------------------------------------+
// | File:        MemoryPrefs.h                                                                       |
// | Description: Notification preferences kept in a map, for the comparison tests of the             |
// |              notification gate.                                                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/notify/Preferences.h"

#include <doctest/doctest.h>

#include <chrono>
#include <cmath>
#include <cstring>
#include <map>

using namespace updraft::notify;
using namespace std::chrono;

class MemoryPrefs : public Preferences
{
public:
    bool value(const std::string& key, bool fallback) const override
    {
        const auto it = values.find(key);

        return it == values.end() ? fallback : it->second;
    }

    void setValue(const std::string& key, bool on) override { values[key] = on; }

    std::map<std::string, bool> values;
};
