// +--------------------------------------------------------------------------------------------------+
// | File:        EndMime.h                                                                           |
// | Description: Frees a curl MIME message of the mail sender.                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <curl/curl.h>

namespace updraft::mail
{

struct EndMime
{
    void operator()(curl_mime* m) const { curl_mime_free(m); }
};

} // namespace updraft::mail
