// +--------------------------------------------------------------------------------------------------+
// | File:        MessagesReader.h                                                                    |
// | Description: Writes and reads the messages in an old client's state file, leaving out damaged    |
// |              ones.                                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/legacy/State.h"

namespace updraft::legacy
{

class MessagesReader
{
public:
    static base::Json write(const std::vector<State::Message>& all);

    // A damaged one is left out: nothing depends on it.
    static std::vector<State::Message> read(const base::Json& all);
};

} // namespace updraft::legacy
