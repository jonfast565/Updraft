// +--------------------------------------------------------------------------------------------------+
// | File:        SystemPart.h                                                                        |
// | Description: How one kind of thing is read and changed on this machine.                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/model/Export.h"
#include "updraft/model/SystemItem.h"
#include "updraft/model/SystemState.h"

#include <string>
#include <vector>

namespace updraft
{

// How one kind of thing is read and changed on this machine.
class UPDRAFT_MODEL_EXPORT SystemPart
{
public:
    struct Seen
    {
        SystemState
            // InPlace, Restart (in place once it has started again) or Differs; anything else: it can't or must not be
            // changed
            state;
        base::Json now; // what is there, enough to put it back; null = nothing is there
        bool managed =
            // somebody else sets values of this kind on this machine, and there is one: unless it is ours, it is theirs
            false;
    };

    struct Done
    {
        bool ok = true;
        std::string why;
    };

    virtual ~SystemPart() = default;
    virtual Seen look(const SystemItem& item) = 0; // changes nothing

    virtual Done keep(const SystemItem&, const base::Json&)
    {
        return {};
    } // puts away what `now` alone can't bring back

    virtual Done apply(const SystemItem& item, const base::Json& now) = 0;
    virtual Done restore(const SystemItem& item, const base::Json& before) = 0;

    virtual bool same(const base::Json& a, const base::Json& b) const { return a == b; }

    virtual void tidy(const std::vector<base::Json>&) {} // what was put away and is none of these can go
};

} // namespace updraft
