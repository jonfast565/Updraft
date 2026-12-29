// +--------------------------------------------------------------------------------------------------+
// | File:        ReleasesCommand.h                                                                   |
// | Description: updraftctl fleet releases|github-token: what is in the fleet server's library, how  |
// |              it stands with the packages whose releases it fetches from GitHub, and the token it |
// |              reads them with.                                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"

#include <string>
#include <vector>

// updraftctl fleet releases|github-token: what is in the fleet server's library, how it stands with the packages whose
// releases it fetches from GitHub, and the token it reads them with. That one is typed unseen or comes from a file, and
// is never shown.
class ReleasesCommand
{
public:
    static int releases(const std::vector<std::string>& args);    // after "releases"
    static int githubToken(const std::vector<std::string>& args); // after "github-token"

private:
    using Json = updraft::base::Json;

    static int fail(const std::string& why);
    static bool isBusy(const updraft::base::Json& answer);

    static std::string standing(const Json& followed); // of one package
    static void print(const Json& answer);
};
