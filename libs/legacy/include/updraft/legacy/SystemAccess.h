// +--------------------------------------------------------------------------------------------------+
// | File:        SystemAccess.h                                                                      |
// | Description: What the fleet's settings below `system` need from an old system.                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/Export.h"
#include "updraft/legacy/Registry.h"
#include "updraft/model/SystemItem.h"

#include <cstdint>
#include <string>

namespace updraft::legacy
{

class Host;

// What the fleet's settings below `system` need from an old system. Paths and names are in the system's own characters.
class UPDRAFT_LEGACY_EXPORT SystemAccess
{
public:
    using Readers = SystemItem::Readers;
    virtual ~SystemAccess() = default;
    virtual std::string system() const = 0; // as in SystemItems::systems()

    // Files. Rights say whose a file is and who may use it, in the system's own form; "" where a disk knows no such
    // thing.
    virtual std::string real(const std::string& path) const
    {
        return path;
    } // where a program like this one finds that file

    virtual bool guarded(const std::string&) const
    {
        return true;
    } // nobody but administrators can swap a folder on the way there, or lead it elsewhere

    virtual std::string rights(const std::string& path) const = 0;
    virtual bool setRights(const std::string& path, const std::string& rights) const = 0;
    virtual bool fits(Readers who,
                      const std::string& rights) const = 0; // the ones named can read it, and for Admins nobody else
    virtual std::string rightsFor(Readers who,
                                  const std::string& rights) const = 0; // made of those it has; "" = of a new file
    virtual bool restricts(const std::string& path) const = 0;          // the disk there knows rights
    virtual bool put(const std::string& from, const std::string& to) const = 0; // in place of what is there

    virtual Registry* registry() const { return nullptr; } // the computer's own, not one for old programs

    // Services, as Windows NT has them.
    struct Service
    {
        static constexpr int kAutomatic = 2; // `start`; less: a driver's
        static constexpr int kByHand = 3;
        static constexpr int kDisabled = 4;
        bool there = false;
        bool up = false;
        bool busy = false;
        int start = 0;
        std::string fixed;   // why nobody changes it
        std::string trouble; // why it can't be read
    };

    virtual bool services() const { return false; }

    virtual Service service(const std::string&) const { return {}; }

    virtual std::string setStart(const std::string&, int) const { return "unsupported"; } // "" or why not

    virtual std::string run(const std::string&, bool) const { return "unsupported"; } // waits until it is up, or down
};

} // namespace updraft::legacy
