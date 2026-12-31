// +--------------------------------------------------------------------------------------------------+
// | File:        AlertWords.h                                                                        |
// | Description: Alerts as people read them: with the titles of their rules and the names of their   |
// |              machines, and which are silenced.                                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "AlertMessage.h"
#include "AlertStore.h"
#include "MachineStore.h"
#include "updraft/base/Json.h"
#include "updraft/base/Time.h"

#include <map>
#include <set>
#include <string>
#include <vector>

// Alerts as people read them: with the titles of their rules and the names of their machines, and which are silenced.
class AlertWords
{
public:
    using Json = updraft::base::Json;
    using TimePoint = updraft::base::TimePoint;

    // `contacts`: those of this moment, which whoever asks keeps.
    AlertWords(const AlertStore& store, const MachineStore& machines,
               const std::vector<MachineStore::Contact>& contacts)
        : m_store(store),
          m_machines(machines),
          m_contacts(contacts)
    {}

    std::map<std::string, std::string> titles() const;
    std::vector<AlertMessage::Line> lines(const std::vector<AlertStore::Alert>& alerts) const;
    std::set<std::string> silenced(TimePoint now) const;    // machines
    static std::string eventTitle(const std::string& rule); // "" = a compliance rule

private:
    const AlertStore& m_store;
    const MachineStore& m_machines;
    const std::vector<MachineStore::Contact>& m_contacts;
};
