#pragma once
#include "updraft/fleet/ScriptLint.h"
#include "updraft/fleet_ui/Export.h"
#include "updraft/fleet_ui/PrivateScripts.h"
#include "updraft/fleet_ui/PushPlanner.h"

#include <QHash>
#include <QSet>

namespace updraft::fleet_ui {

// A script as it was when Run was pressed, and who it is for. The confirmation shows it and the signature covers it:
// typing on in the editor changes neither.
struct ScriptRunRequest {
    fleet::Script script;
    PushTarget target;
    int validMinutes = 60;
    QString name;   // the file's, for people
    bool named = true;                               // false: `name` only says which one it is, it is no file's name
    std::optional<fleet::TaskSchedule> schedule{};   // when it runs by itself; the confirmation asks, and starts from this
};

// Who a run reaches, from what the console knows: a machine's platform and whether it is online. Whether its owner allows
// the language only the agent knows.
class UPDRAFT_FLEET_UI_EXPORT ScriptReach {
public:
    QStringList run, offline, cannot;   // names: will run it, will when back in time, have no such language
    int machines() const { return int(run.size() + offline.size() + cannot.size()); }
    QString text(const QString &language) const;   // "12 machines will run it · 2 offline (only if back in time) · 1 can't run Zsh"
    static ScriptReach of(const QJsonArray &machines, const PushTarget &target, const QString &interpreter);
    static QStringList platforms(const QJsonArray &machines, const PushTarget &target);
};

// Arguments and checks as they are typed: "--role web \"two words\"", and a check a line.
class UPDRAFT_FLEET_UI_EXPORT LimitsText {
public:
    static QString arguments(const fleet::Script &s);
    static QString check(const fleet::ScriptCheck &c);
    static QString checks(const fleet::Script &s);
};

// The rules for asking before a run.
class UPDRAFT_FLEET_UI_EXPORT RunRules {
public:
    static constexpr int kMany = 20;
    // Everyone, or more than 20 machines: their number has to be typed in.
    static bool needsNumber(const PushTarget &t, int machines) { return t.all || machines > kMany; }
};

// The runs of this session, so that running the same thing again on the same one machine need not ask twice.
class UPDRAFT_FLEET_UI_EXPORT ScriptRuns {
public:
    void sent(const QString &command, const ScriptRunRequest &r);
    void results(const QString &command, const QJsonArray &machines);   // GET /admin/commands/<id>/machines "machines"
    // True only when exactly this script, with these arguments, checks and limits, already ran on this one machine.
    bool mayRunAgain(const ScriptRunRequest &r) const;

private:
    static QString key(const ScriptRunRequest &r, const QString &machine);
    QHash<QString, ScriptRunRequest> m_sent;
    QSet<QString> m_ran;
};

} // namespace updraft::fleet_ui
