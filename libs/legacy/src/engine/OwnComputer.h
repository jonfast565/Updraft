// +--------------------------------------------------------------------------------------------------+
// | File:        OwnComputer.h                                                                       |
// | Description: What is told of this computer itself: its name, its maker, its disks, as the server |
// |              takes it.                                                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Common.h"
#include "updraft/model/ComputerDetails.h"
#include "updraft/model/DiskReport.h"
#include "updraft/stuffit/Charset.h"

#include <string>

namespace updraft::legacy
{

// What is told of this computer itself: its name, its maker, its disks, as the server takes it.
class OwnComputer
{
public:
    explicit OwnComputer(Common& common);

    ComputerDetails details() const;
    DiskReport disks() const;
    static std::string reportedName(const std::string& name, Charset::Name charset);

private:
    Common& m_common;
};

} // namespace updraft::legacy
