// +--------------------------------------------------------------------------------------------------+
// | File:        FetchedFile.h                                                                       |
// | Description: A file fetched from GitHub with its ETag, or word that it has not changed.          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/github/Export.h"

#include <string>

namespace updraft
{

struct UPDRAFT_GITHUB_EXPORT FetchedFile
{
    std::string bytes;
    std::string etag;
    bool notModified = false; // the server answered 304 to the supplied ETag; bytes empty
};

} // namespace updraft
