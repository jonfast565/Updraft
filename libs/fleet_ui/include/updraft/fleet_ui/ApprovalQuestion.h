#pragma once
#include "updraft/keys/ApprovalKey.h"

#include <QString>
#include <functional>

namespace updraft::fleet_ui
{

// What is put to a person before something is approved, whichever window asks. The answer may come later.
struct ApprovalQuestion
{
    QString title, summary, warning, verb;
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

// Yes or no before something is given up. `yes` runs only for yes.
struct SureQuestion
{
    QString title, words, verb;
    using Ask = std::function<void(const SureQuestion& question, std::function<void()> yes)>;
};

} // namespace updraft::fleet_ui
