// +--------------------------------------------------------------------------------------------------+
// | File:        StatusVerb.h                                                                        |
// | Description: updraftctl fleet status: versions, failures and silent machines of each product.    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "fleet/FleetVerb.h"

#include <string>

// updraftctl fleet status: versions, failures and silent machines of each product.
class StatusVerb : public FleetVerb
{
public:
    using FleetVerb::FleetVerb;

    int run() const override;

    // "newest 2.1.0: 40 attempts, 3 failed (7.5%)"; *above is set when the failure rate passes maxRate.
    static std::string newestVersionLine(const updraft::base::Json& product, double maxRate, bool* above);

private:
    // "<a> ×<n>" for each entry of a list, joined.
    static std::string counted(const updraft::base::Json& list, const std::string& name, const std::string& count,
                               const std::string& sep);
    static void printProduct(const updraft::base::Json& pr, int stale, double maxRate);
};
