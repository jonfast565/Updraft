// +--------------------------------------------------------------------------------------------------+
// | File:        EndList.h                                                                           |
// | Description: Frees a curl list of the mail sender.                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <curl/curl.h>

namespace updraft::mail
{

struct EndList
{
    void operator()(curl_slist* l) const { curl_slist_free_all(l); }
};

} // namespace updraft::mail
