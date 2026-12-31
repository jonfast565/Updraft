#include "NtWeb.h"

#include "Answer.h"
#include "NtFeatures.h"
#include "Request.h"
#include "SystemDll.h"
#include "WinHttp.h"

#include <cstdlib>
#include <winhttp.h>

namespace updraft::win9x
{

bool NtWeb::there()
{
    return WinHttp::get() != nullptr;
}

std::unique_ptr<legacy::Stream> NtWeb::fetch(const legacy::Address& file, const std::optional<legacy::Proxy>& own,
                                             int patience, legacy::WebAccess::Answer* answer, std::string* why)
{
    const WinHttp* http = WinHttp::get();

    if (!http)
    {
        *why = "this Windows cannot fetch that";

        return nullptr;
    }

    auto request = std::make_unique<Request>(*http, file, own, patience);

    if (!request->ask(why))
    {
        answer->elsewhere = request->elsewhere();
        return nullptr;
    }

    answer->length = request->length();
    return std::make_unique<Answer>(std::move(request));
}

} // namespace updraft::win9x
