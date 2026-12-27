// +--------------------------------------------------------------------------------------------------+
// | File:        ServerText.h                                                                        |
// | Description: Text from a fleet server before it is shown: without control characters, which can  |
// |              move a terminal's cursor, change its colours or hide what was printed, and without  |
// |              the ones that turn the direction of the text around.                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/fleet_client/Export.h"

#include <string>
#include <string_view>

namespace updraft::fleet_client
{

// Text from a fleet server before it is shown: without control characters, which can move a terminal's cursor, change
// its colours or hide what was printed, and without the ones that turn the direction of the text around.
class UPDRAFT_FLEET_CLIENT_EXPORT ServerText
{
public:
    static std::string line(std::string_view s);   // nothing but one line
    static std::string output(std::string_view s); // a program's output: line ends and tabs stay
    // Every string (and key) of an answer; output() for a member called "data", line() for the rest.
    static base::Json clean(const base::Json& answer);

private:
    static bool hidden(char16_t c);
    static std::string without(std::string_view s, bool lines);
};

} // namespace updraft::fleet_client
