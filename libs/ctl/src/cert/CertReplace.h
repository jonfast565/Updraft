// +--------------------------------------------------------------------------------------------------+
// | File:        CertReplace.h                                                                       |
// | Description: cert replace ID NEW.csr: its key was stolen, another account takes its place at     |
// |              once.                                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "cert/TrustChange.h"

// cert replace ID NEW.csr: its key was stolen, another account takes its place at once.
class CertReplace : public TrustChange
{
public:
    using TrustChange::TrustChange;

    int run() const override;
};
