#pragma once
#include "updraft/keys/SigningKey.h"

#include <QString>
#include <functional>

namespace updraft::fleet_ui {

// What is put to a person before something is signed, whichever window asks. The answer may come later.
struct SignQuestion {
    QString title, summary, warning, verb;
    bool lossy = false;        // the warning is about something lost for good: it has to be ticked
    bool needReason = false;   // they go on against advice, and say why
    bool byServer = false;     // the fleet server signs, so no key is asked for
    QString withoutKey = {};        // the fleet server signs it, too, and a key only adds to it: what is missing without one

    struct Signed { keys::KeyRef key; QString reason; };
    using Answer = std::function<void(const Signed &)>;   // runs only for yes; never when they said no or closed the window
    using Ask = std::function<void(const SignQuestion &question, Answer answer)>;
};

// Yes or no before something is given up. `yes` runs only for yes.
struct SureQuestion {
    QString title, words, verb;
    using Ask = std::function<void(const SureQuestion &question, std::function<void()> yes)>;
};

} // namespace updraft::fleet_ui
