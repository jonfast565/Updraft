// +--------------------------------------------------------------------------------------------------+
// | File:        ListFree.h                                                                          |
// | Description: Frees a curl list when its owner goes.                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <curl/curl.h>

namespace updraft::io
{

struct ListFree
{
    void operator()(curl_slist* l) const { curl_slist_free_all(l); }
};

} // namespace updraft::io
