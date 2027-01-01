// +--------------------------------------------------------------------------------------------------+
// | File:        DiskHost.h                                                                          |
// | Description: What the parts of the Files window know of it: the session, the folder that is      |
// |              shown, and the person.                                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/files/Messages.h"
#include "updraft/session_ui/DiskFolder.h"

#include <QString>

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace updraft::fleet_ui
{

class SureDesk;

// What the parts of the Files window know of it: the session, the folder that is shown, and the person.
class DiskHost
{
public:
    virtual ~DiskHost() = default;

    virtual bool live() const = 0;
    virtual const files::Messages::Welcome& welcome() const = 0;
    virtual const DiskFolder& folder() const = 0;
    virtual QString machineName() const = 0;
    virtual void say(const QString& text, int tone) = 0;
    virtual SureDesk& question() = 0;
    virtual void changed() = 0;
    // Which of these are on the machine.
    virtual void there(const std::vector<std::string>& paths,
                       std::function<void(const std::vector<std::string>&)> then) = 0;
    virtual void add(const files::Operation& op, const std::vector<std::string>& mine) = 0;
    virtual std::uint32_t measure(const std::vector<std::string>& paths) = 0;
};

} // namespace updraft::fleet_ui
