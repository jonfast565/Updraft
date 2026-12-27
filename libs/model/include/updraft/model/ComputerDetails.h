// +--------------------------------------------------------------------------------------------------+
// | File:        ComputerDetails.h                                                                   |
// | Description: What tells a computer apart from the others: its name, make, addresses and who sits |
// |              at it.                                                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/model/Export.h"

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft
{

// What tells a computer apart from the others: its name, make, addresses and who sits at it. An empty field is not
// known. A machine sends it with `report.details`, and its own window shows it.
struct UPDRAFT_MODEL_EXPORT ComputerDetails
{
    static constexpr std::size_t kMaxText = 100;
    static constexpr std::size_t kMaxList = 8;
    std::string name;
    std::string maker;
    std::string model;
    std::string serial;
    std::string system;
    std::string processor;
    std::string user;
    // IPv4, and "aa:bb:cc:dd:ee:ff"
    std::vector<std::string> addresses;
    std::vector<std::string> macs;

    base::Json toJson() const;                                       // only what is known, cut to what read() takes
    static std::optional<ComputerDetails> read(const base::Json& j); // null when any of it is not as it should be
    // One line without anything invisible, at most kMaxText long.
    static std::string tidy(std::string_view text);
    // "" for the texts that makers leave where a serial number belongs.
    static std::string serialNumber(std::string_view text);
    static bool validAddress(std::string_view text);
    static bool validMac(std::string_view text);
    bool operator==(const ComputerDetails&) const = default;

private:
    struct Field
    {
        const char* key;
        std::string ComputerDetails::* text;
    };

    static const Field kFields[7];

    static bool readText(const base::Json& value, std::string* out);
    static bool readList(const base::Json& value, bool (*valid)(std::string_view), std::vector<std::string>* out);
    bool readMember(const std::string& key, const base::Json& value); // false: not known, or not as it should be
};

} // namespace updraft
