// +--------------------------------------------------------------------------------------------------+
// | File:        GuardedPush.h                                                                       |
// | Description: A push with a snapshot before it: takes the snapshot and waits for it, and says how |
// |              to go back afterwards.                                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Admin.h"
#include "SnapshotFirst.h"
#include "updraft/base/CommandLine.h"
#include "updraft/base/Json.h"
#include "updraft/sealed_script/PageReader.h"

#include <string>

// A push with a snapshot before it: takes the snapshot and waits for it, and says how to go back afterwards.
class GuardedPush
{
public:
    GuardedPush(const updraft::base::CommandLine& p, const Admin& admin)
        : m_p(p),
          m_admin(admin)
    {}

    // The snapshot command signed, sent and waited for. Anything but kOk means the push must not go out. *last becomes
    // the highest serial the server holds then.
    int snapshot(const SnapshotFirst& s, const std::string& key, const std::string& account, std::int64_t* last) const;
    // Waits for the machines the push names, then says how to go back: as the next step when it failed.
    int after(const SnapshotFirst& s, const std::string& id, updraft::sealed_script::PageReader& reader) const;

    static std::int64_t highestSerial(const updraft::base::Json& commands,
                                      const std::string& account); // the account's next command counts on from it

private:
    const updraft::base::CommandLine& m_p;
    const Admin& m_admin;
};
