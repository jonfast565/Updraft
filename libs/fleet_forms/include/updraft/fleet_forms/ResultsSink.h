// +--------------------------------------------------------------------------------------------------+
// | File:        ResultsSink.h                                                                       |
// | Description: What shows results as they come in.                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet_forms/Export.h"
#include "updraft/results/Report.h"
#include "updraft/results/TextStore.h"

#include <QString>

namespace updraft::fleet_ui
{

// What shows results as they come in.
class UPDRAFT_FLEET_FORMS_EXPORT ResultsSink
{
public:
    enum class Blank
    {
        Nothing,
        Asking,
        Refused
    }; // why there is nothing yet
    virtual ~ResultsSink() = default;
    virtual void clear(const QString& why, Blank blank) = 0;
    virtual void setReport(const results::Report& report, std::shared_ptr<const results::TextStore> texts,
                           const QString& problem) = 0;
};

} // namespace updraft::fleet_ui
