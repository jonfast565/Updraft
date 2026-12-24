#pragma once
#include "updraft/fleet_ui/Export.h"

#include <QSettings>
#include <QString>

#include <functional>
#include <memory>
#include <string>

namespace updraft::fleet_ui {

// By which key a machine is recognised, and what follows when the operator compared it. All a session window knows about
// trust goes through here.
class UPDRAFT_FLEET_UI_EXPORT SessionPeer {
public:
    virtual ~SessionPeer() = default;

    // key: the one that has to answer. "" = it is not settled: the operator compares whatever answers, before anything is
    // sent to it. why: there is to be no session at all. compareAnyway: the operator asked to look at a changed key.
    using Known = std::function<void(const QString &why, const std::string &key)>;
    virtual void look(bool compareAnyway, Known then) = 0;

    virtual QString doubt(const std::string &answered) const = 0;     // why it has to be compared
    virtual QString print(const std::string &answered) const = 0;     // what is compared
    virtual void compared(const std::string &answered) = 0;           // the operator's word that it is the machine
    virtual QString changed(const std::string &answered) const = 0;   // another key answered than had to

    // The keys this console kept from earlier sessions (DeskPins).
    static std::unique_ptr<SessionPeer> pinned(QSettings *settings, const QString &machine, const QString &name);
};

} // namespace updraft::fleet_ui
