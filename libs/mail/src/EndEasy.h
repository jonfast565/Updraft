// +--------------------------------------------------------------------------------------------------+
// | File:        EndEasy.h                                                                           |
// | Description: Frees a curl handle of the mail sender.                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <curl/curl.h>

namespace updraft::mail
{

struct EndEasy
{
    void operator()(CURL* c) const { curl_easy_cleanup(c); }
};

} // namespace updraft::mail
