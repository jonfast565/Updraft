// +--------------------------------------------------------------------------------------------------+
// | File:        EasyFree.h                                                                          |
// | Description: Owning handles for the curl objects a call makes.                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <curl/curl.h>

namespace updraft::io
{

// Owning handles for the curl objects a call makes.
struct EasyFree
{
    void operator()(CURL* e) const { curl_easy_cleanup(e); }
};

} // namespace updraft::io
