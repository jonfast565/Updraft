// +--------------------------------------------------------------------------------------------------+
// | File:        VersionSource.h                                                                     |
// | Description: What SystemProbe says of the running system's version: a class for each system.     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/uds/SystemProbe.h"

#include <string>

namespace updraft::uds
{

// What SystemProbe says of the running system's version: a class for each system.
class VersionSource
{
public:
    VersionSource() = default;
    VersionSource(const VersionSource&) = delete;
    VersionSource& operator=(const VersionSource&) = delete;
    virtual ~VersionSource() = default;

    static const VersionSource& here();

    virtual std::string osVersion() const = 0;

    virtual std::string productVersion() const { return osVersion(); } // "": unknown
};

} // namespace updraft::uds
