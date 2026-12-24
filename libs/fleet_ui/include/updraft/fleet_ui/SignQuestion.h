#pragma once
#include "updraft/keys/SigningKey.h"

#include <QString>
#include <functional>

namespace updraft::fleet_ui {

// What is put to a person before their key signs something, whichever window asks. The answer may come later; the key is
// none when they said no, and then nothing is signed.
struct SignQuestion {
    QString title, summary, warning, verb;
    bool lossy = false;        // the warning is about something lost for good: it has to be ticked
    bool needReason = false;   // they go on against advice, and say why
    keys::Role role = keys::Role::Commands;

    using Answer = std::function<void(const keys::KeyRef &key, const QString &reason)>;
    using Ask = std::function<void(const SignQuestion &question, Answer answer)>;
};

// Yes or no before something is given up. `yes` runs only for yes.
struct SureQuestion {
    QString title, words, verb;
    using Ask = std::function<void(const SureQuestion &question, std::function<void()> yes)>;
};

} // namespace updraft::fleet_ui
