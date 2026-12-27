// +--------------------------------------------------------------------------------------------------+
// | File:        Numeric.h                                                                           |
// | Description: Numeric addresses, as the agent's own functions of the system take them.            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <string>
#include <vector>

namespace updraft::settings
{

// Numeric addresses, as the agent's own functions of the system take them.
class Numeric
{
public:
    static bool digit(char c) { return c >= '0' && c <= '9'; }

public:
    static bool four(const std::string& t, bool* any);

    static bool six(const std::string& t, bool* any);

private:
    static bool groups(const std::string& t, std::vector<int>* out);
};

} // namespace updraft::settings
