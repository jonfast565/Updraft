// +--------------------------------------------------------------------------------------------------+
// | File:        BesideChange.h                                                                      |
// | Description: Windows 95 lets nobody replace a program that runs.                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "OwnChange.h"

#include <string>

namespace updraft::legacy
{

// Windows 95 lets nobody replace a program that runs. So the new client is put beside this one, shows that it runs, and
// does the rest once this one has ended: Cli's take-over.
class BesideChange final : public OwnChange
{
public:
    using OwnChange::OwnChange;

    bool handOver(const Product& product, const Offer& offer, const std::string& file, std::string* why) override;
};

} // namespace updraft::legacy
