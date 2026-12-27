// +--------------------------------------------------------------------------------------------------+
// | File:        CommandsReader.h                                                                    |
// | Description: Writes and reads the commands in an old client's state file, refusing a damaged     |
// |              record so that none runs twice.                                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/legacy/State.h"

namespace updraft::legacy
{

class CommandsReader
{
public:
    static base::Json write(const State::Commands& c);

    // Damaged, it is the whole record that is: a command must not run twice.
    static std::optional<State::Commands> read(const base::Json& o);
};

} // namespace updraft::legacy
