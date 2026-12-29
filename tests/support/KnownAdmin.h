// +--------------------------------------------------------------------------------------------------+
// | File:        KnownAdmin.h                                                                        |
// | Description: The name and the token of the admin that TestAdmin signs in, apart from it for      |
// |              suites without a real server.                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once

namespace updraft::test
{

// The name and the token of the admin that TestAdmin signs in, apart from it for suites without a real server.
struct KnownAdmin
{
    static constexpr const char* kName = "test-admin";
    static constexpr const char* kToken = "7e57ad317e57ad317e57ad317e57ad317e57ad317e57ad317e57ad317e57ad31";
};

} // namespace updraft::test
