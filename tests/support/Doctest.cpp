// doctest itself. Every suite needs this file, and so gets what is in it.
#define DOCTEST_CONFIG_IMPLEMENT
#include <doctest/doctest.h>

#include <cstdlib>

namespace
{

// No suite, and no program a suite starts, may touch this computer's real Keychain or credential store,
// nor use the fleet server its owner signed in to or their signing key.
[[maybe_unused]] const bool kNoRealSecretStore = []
{
#ifdef _WIN32
    return _putenv_s("UPDRAFT_SECRET_STORE", "memory") == 0 &&
           _putenv_s("UPDRAFT_FLEET_PROFILE", "no-such-folder/profile.json") == 0;
#else
    return setenv("UPDRAFT_SECRET_STORE", "memory", 1) == 0 &&
           setenv("UPDRAFT_FLEET_PROFILE", "/dev/null/profile.json", 1) == 0 && unsetenv("UPDRAFT_FLEET_SERVER") == 0 &&
           unsetenv("UPDRAFT_FLEET_SESSION") == 0 && unsetenv("UPDRAFT_APPROVAL_KEY") == 0;
#endif
}();

} // namespace
