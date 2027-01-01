#include "updraft/fleet/SessionProof.h"

#include "updraft/model/DocumentKind.h"
#include "updraft/model/KeyFingerprint.h"
#include "updraft/model/Signature.h"

#include <cstddef>

namespace updraft::fleet
{

std::string SessionProof::text(std::string_view session, std::string_view viewerKey, std::string_view hostKey,
                               std::string_view machineId, Use use)
{
    static constexpr const char* kUses[] = { "desktop\n", "terminal\n", "manage\n", "files\n" };
    std::string kUse = kUses[std::size_t(use)];

    for (const std::string_view part : { session, viewerKey, hostKey, machineId })
    {
        kUse +=
            char(part.size()); // every part is shorter than 256 bytes; its length keeps two splits from reading alike
        kUse.append(part);
    }

    return kUse;
}

bool SessionProof::approvedBy(std::string_view machineKey, std::string_view signature, std::string_view text)
{
    return Signature{ KeyFingerprint::of(machineKey), std::string(signature) }.verify(DocumentKind::Session, text,
                                                                                      machineKey);
}

} // namespace updraft::fleet
