// +--------------------------------------------------------------------------------------------------+
// | File:        CertRenew.h                                                                         |
// | Description: cert renew [ID.csr]: every request that proves itself, or this one.                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "cert/TrustChange.h"

// cert renew [ID.csr]: every request that proves itself, or this one.
class CertRenew : public TrustChange
{
public:
    using TrustChange::TrustChange;

    int run() const override;

private:
    int renewOne() const;
};
