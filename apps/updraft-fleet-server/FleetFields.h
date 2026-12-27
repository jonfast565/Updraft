// +--------------------------------------------------------------------------------------------------+
// | File:        FleetFields.h                                                                       |
// | Description: Checks on untrusted report fields shared by the fleet server's stores.              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <string>

// Checks on untrusted report fields shared by the fleet server's stores. Lengths count UTF-16 units, as the Qt
// server did, so a limit accepts and refuses exactly what it always has.
class FleetFields
{
public:
    static bool plainText(const std::string& s, std::size_t max);     // at most `max` units, one line
    static std::string left(const std::string& s, std::size_t units); // the first `units` units
    static bool machineId(const std::string& s);                      // 8-64 lowercase hex digits
    static bool name(const std::string& s, std::size_t max);          // 1..max of [A-Za-z0-9._-]
    static bool isoTime(const std::string& s);                        // ISO 8601, with or without a zone
};
