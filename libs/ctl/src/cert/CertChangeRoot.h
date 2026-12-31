// +--------------------------------------------------------------------------------------------------+
// | File:        CertChangeRoot.h                                                                    |
// | Description: cert change-root: another root; machines follow by themselves.                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "cert/TrustChange.h"

// cert change-root: another root; machines follow by themselves.
class CertChangeRoot : public TrustChange
{
public:
    using TrustChange::TrustChange;

    int run() const override;
};
