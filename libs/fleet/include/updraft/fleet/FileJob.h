// +--------------------------------------------------------------------------------------------------+
// | File:        FileJob.h                                                                           |
// | Description: One file operation for each of the machines of a command, also of those that are    |
// |              off now.                                                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/files/Operation.h"
#include "updraft/fleet/Export.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::fleet
{

// One file operation for each of the machines of a command, also of those that are off now. What it is, with every name
// in it, travels in a SealedLetter (sealed_script::FileJobSealer makes it); in the clear is only what the fleet server
// has to know to keep the files that go along.
struct UPDRAFT_FLEET_EXPORT FileJob
{
    static constexpr std::size_t kMaxLetter = 64 * 1024;
    static constexpr std::size_t kParcelName = 32; // hexadecimal digits

    // in the clear
    std::string sealed;
    std::string parcel;     // what is sent lies on the server's shelf under this name; "" = nothing is sent
    std::uint64_t size = 0; // of that
    bool back = false;      // each machine puts a parcel there

    // in the letter
    files::Operation op;              // its paths may begin with a place
    std::string key;                  // of the parcel
    std::vector<std::string> readers; // public keys: whom a machine locks its parcel for

    static bool read(const base::Json& o, FileJob* out, std::string* why);
    static base::Json toJson(const FileJob& job); // what is in the clear

    std::string letter() const;
    bool readLetter(std::string_view text, std::string* why);

    base::Json shown() const;     // all of it that a person reads before they approve it
    std::string describe() const; // "Send report.pdf and 2 more to {shared}"

    static bool validParcel(std::string_view name);

private:
    std::string problem() const; // whether the two halves say the same

    static bool refuse(std::string* why, const std::string& text);
};

} // namespace updraft::fleet
