// +--------------------------------------------------------------------------------------------------+
// | File:        ProfileReader.h                                                                     |
// | Description: Reads one profile as it is written: which keys belong to its kind, and what kind of |
// |              value each has.                                                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/fleet/BootProfile.h"
#include "updraft/fleet/FileRef.h"

namespace updraft::fleet
{

// Reads one profile as it is written: which keys belong to its kind, and what kind of value each has. What a value may
// be is Netboot::check's to say, so a form and the parser agree.
class ProfileReader
{
public:
    static bool refuse(std::string* why, const std::string& msg)
    {
        if (why)
        {
            *why = msg;
        }

        return false;
    }

public:
    static bool read(const base::Json& p, const std::string& at, bool typed, BootProfile* out, std::string* why);

private:
    static bool keys(const base::Json& p, const BootProfile& b, const std::string& at, std::string* why);

    static FileRef file(const base::Json& f) { return { f["name"].asString(), f["sha256"].asString() }; }

    static bool readFiles(const base::Json& p, const std::string& at, BootProfile* out, std::string* why);

    static bool readDrivers(const base::Json& p, const std::string& at, BootProfile* out, std::string* why);

    // The machine's architecture and hypervisor, and whether it gets that one's guest tools.
    static bool readGuest(const base::Json& p, const std::string& at, BootProfile* out, std::string* why);
};

} // namespace updraft::fleet
