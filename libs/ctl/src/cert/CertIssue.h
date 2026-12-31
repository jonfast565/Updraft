// +--------------------------------------------------------------------------------------------------+
// | File:        CertIssue.h                                                                         |
// | Description: cert issue ID.csr: a certificate for a new account.                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "cert/TrustChange.h"

// cert issue ID.csr: a certificate for a new account.
class CertIssue : public TrustChange
{
public:
    using TrustChange::TrustChange;

    int run() const override;
};
