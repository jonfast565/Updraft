// +--------------------------------------------------------------------------------------------------+
// | File:        CertRevoke.h                                                                        |
// | Description: cert revoke ID: ends an account at once, for good.                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "cert/TrustChange.h"

// cert revoke ID: ends an account at once, for good.
class CertRevoke : public TrustChange
{
public:
    using TrustChange::TrustChange;

    int run() const override;
};
