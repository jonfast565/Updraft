// +--------------------------------------------------------------------------------------------------+
// | File:        ApprovalQuestion.h                                                                  |
// | Description: What is put to a person before something is approved, whichever window asks.        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/keys/KeyRef.h"

#include <QString>

#include <functional>

namespace updraft::fleet_ui
{

// What is put to a person before something is approved, whichever window asks. The answer may come later.
struct ApprovalQuestion
{
    QString title;
    QString summary;
    QString warning;
    QString verb;
    bool lossy = false;      // the warning is about something lost for good: it has to be ticked
    bool needReason = false; // they go on against advice, and say why
    bool byServer = false;   // the fleet server approves, so no key is asked for
    QString
        withoutKey = {}; // the fleet server approves it, too, and a key only adds to it: what is missing without one

    struct Approved
    {
        keys::KeyRef key;
        QString reason;
    };

    using Answer =
        std::function<void(const Approved&)>; // runs only for yes; never when they said no or closed the window
    using Ask = std::function<void(const ApprovalQuestion& question, Answer answer)>;
};

} // namespace updraft::fleet_ui
