// +--------------------------------------------------------------------------------------------------+
// | File:        ParcelFiles.h                                                                       |
// | Description: What machines left for a file-job that gets files: into a folder for each of them.  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Admin.h"
#include "updraft/base/CommandLine.h"
#include "updraft/base/Json.h"

#include <string>
#include <vector>

// What machines left for a file-job that gets files: into a folder for each of them.
class ParcelFiles
{
public:
    ParcelFiles(const updraft::base::CommandLine& p, const Admin& admin)
        : m_p(p),
          m_admin(admin)
    {}

    // Into --out, those of the machines that were named or of all. The exit code.
    int save(const updraft::base::Json& parcels) const;

private:
    // Saves one; the reason why not, or "".
    std::string one(const updraft::base::Json& parcel, const std::string& name, const std::vector<std::string>& keys,
                    const std::vector<std::string>& machineKeys) const;

    const updraft::base::CommandLine& m_p;
    const Admin& m_admin;
};
