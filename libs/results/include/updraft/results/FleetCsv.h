// +--------------------------------------------------------------------------------------------------+
// | File:        FleetCsv.h                                                                          |
// | Description: The fleet server's lists as CSV, for a spreadsheet or a ticket.                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/results/Export.h"

#include <string>
#include <vector>

namespace updraft::results
{

// The fleet server's lists as CSV, for a spreadsheet or a ticket. Every field is quoted, free of control characters and
// never a formula (ResultFile::csvField): labels, notes and evidence come from machines and other people.
class UPDRAFT_RESULTS_EXPORT FleetCsv
{
public:
    // "machines" of GET /admin/machines: one line each, in the order given.
    static std::string machines(const base::Json& list);
    // "rules" of GET /admin/compliance: a line for each machine that fails or is excepted; one without a machine for a
    // rule that has none. The counts stand on every line.
    static std::string compliance(const base::Json& rules);
    // "changes" of GET /admin/changes, in the order given.
    static std::string changes(const base::Json& list);

private:
    static std::string line(const std::vector<std::string>& fields);
    static std::string joined(const base::Json& list);
};

} // namespace updraft::results
