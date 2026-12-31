#include "SystemWeb.h"

#include "Answer.h"

#include <cstdlib>
#include <CoreServices/CoreServices.h>
#include <SystemConfiguration/SystemConfiguration.h>

namespace updraft::macosx
{

std::unique_ptr<legacy::Stream> SystemWeb::fetch(const legacy::Address& file, const std::optional<legacy::Proxy>& own,
                                                 int patience, legacy::WebAccess::Answer* answer, std::string* why)
{
    if (own && !own->user.empty() && file.kind() == legacy::Address::Kind::Https)
    {
        // it would be told to the server too
        *why = "a proxy with a password cannot be used for https on this Mac";

        return nullptr;
    }

    auto otherAnswer = std::make_unique<Answer>(file, own, patience);

    return otherAnswer->ask(answer, why) ? std::move(otherAnswer) : nullptr;
}

} // namespace updraft::macosx
