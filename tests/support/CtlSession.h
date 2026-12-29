// +--------------------------------------------------------------------------------------------------+
// | File:        CtlSession.h                                                                        |
// | Description: Who is signed in for the updraftctl that a suite starts from now on: it takes the   |
// |              token of a session from its environment where there is no secret store, and no      |
// |              suite has a real one.                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <cstdlib>
#include <string>

namespace updraft::test
{

// Who is signed in for the updraftctl that a suite starts from now on: it takes the token of a session from its
// environment where there is no secret store, and no suite has a real one.
class CtlSession
{
public:
    static void use(const std::string& token)
    {
#ifdef _WIN32
        _putenv_s("UPDRAFT_FLEET_SESSION", token.c_str());
#else
        setenv("UPDRAFT_FLEET_SESSION", token.c_str(), 1);
#endif
    }
};

} // namespace updraft::test
