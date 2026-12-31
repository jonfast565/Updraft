// +--------------------------------------------------------------------------------------------------+
// | File:        SignerCheck.h                                                                       |
// | Description: Who signed a vendor's file: a part of a Host that only some systems have.           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/Export.h"
#include "updraft/model/InstallerSpec.h"

#include <string>

namespace updraft::legacy
{

// Who signed a vendor's file: a part of a Host that only some systems have.
class UPDRAFT_LEGACY_EXPORT SignerCheck
{
public:
    virtual ~SignerCheck() = default;

    virtual bool checks(const InstallerSpec::Signer& signer,
                        const std::string& extension) const = 0; // in a file with this extension

    // "" = this signer did, and the signature is good. Unknown is never good.
    virtual std::string problem(const std::string& file, const InstallerSpec::Signer& signer) = 0;
};

} // namespace updraft::legacy
