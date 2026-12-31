// +--------------------------------------------------------------------------------------------------+
// | File:        FetchStart.h                                                                        |
// | Description: Files the fleet has this machine fetch.                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "PartContext.h"
#include "updraft/io/HttpClient.h"

#include <memory>

namespace updraft::agent
{

class FetchDesk;

// Files the fleet has this machine fetch.
class FetchStart
{
public:
    static std::unique_ptr<FetchDesk> make(const PartContext& c, io::HttpClient& http);
};

} // namespace updraft::agent
