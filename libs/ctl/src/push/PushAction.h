// +--------------------------------------------------------------------------------------------------+
// | File:        PushAction.h                                                                        |
// | Description: What updraftctl fleet push sends for one action: which options it reads, the        |
// |              command it makes of them, and what to say about it.                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/CommandLine.h"
#include "updraft/base/Time.h"
#include "updraft/fleet/BuiltCommand.h"
#include "updraft/fleet/CommandTarget.h"

#include <ostream>
#include <string>

// What updraftctl fleet push sends for one action: which options it reads, the command it makes of them, and what to
// say about it. A new action is a class and a line in PushActions.
class PushAction
{
public:
    // What every command has.
    struct Frame
    {
        const updraft::fleet::CommandTarget& target;
        updraft::base::TimePoint now;
        std::int64_t last; // the highest serial of this account
        int minutes;       // how long it stays valid
    };

    explicit PushAction(const updraft::base::CommandLine& p)
        : m_p(p)
    {}

    PushAction(const PushAction&) = delete;
    PushAction& operator=(const PushAction&) = delete;
    virtual ~PushAction() = default;

    virtual bool read() { return true; } // false: it has said on stderr what is wrong

    virtual updraft::fleet::BuiltCommand build(const Frame& frame) const = 0;

    // What has to be on the server before the command is, once the person agreed: "" or why it isn't. build() names it
    // from then on. takeBack(): no command will.
    virtual std::string bring() { return {}; }

    virtual void takeBack() {}

    virtual bool confirmed() const { return true; } // what can't be undone, said by the person

    virtual int minutes() const { return 24 * 60; } // how long it is valid when nobody says

    virtual bool unusuallyLong() const { return false; } // it lasts so long that it needs a right of its own

    virtual bool repeats() const { return false; } // may run at times of its own

    virtual bool sealed() const { return false; } // only the machines and whoever approves can read it

    virtual bool hasOutput() const { return true; } // that fleet output shows

    virtual void sayQueued(const std::string& /*id*/, std::ostream& /*say*/) const {}

    // What to look at next, and with which command.
    virtual void sayNext(const std::string& /*id*/, const Frame& /*frame*/, std::ostream& /*say*/) const {}

    static std::string oneMachine(const updraft::fleet::CommandTarget& t)
    {
        return t.machines.size() == 1 ? t.machines[0] : "ID";
    }

protected:
    static bool wrong(const std::string& why); // says it, and is false

    std::string shownServer() const; // for a command line that is shown

    const updraft::base::CommandLine& m_p;
};
