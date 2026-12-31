// +--------------------------------------------------------------------------------------------------+
// | File:        CertDrop.h                                                                          |
// | Description: cert drop ID FINGERPRINT: ends a certificate that was replaced.                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "cert/TrustChange.h"

// cert drop ID FINGERPRINT: ends a certificate that was replaced.
class CertDrop : public TrustChange
{
public:
    using TrustChange::TrustChange;

    int run() const override;
};
