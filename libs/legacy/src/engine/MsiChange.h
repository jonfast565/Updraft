// +--------------------------------------------------------------------------------------------------+
// | File:        MsiChange.h                                                                         |
// | Description: A client that Windows Installer put there: a newer .msi replaces it.                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "OwnChange.h"

#include <string>

namespace updraft::legacy
{

// A client that Windows Installer put there: a newer .msi replaces it. A copy of this client starts that and waits for
// its end, and puts the version before back when the new one doesn't run: Cli's replace.
class MsiChange final : public OwnChange
{
public:
    using OwnChange::OwnChange;

    bool byCopy() const override { return true; }

    std::string platform() const override;
    bool handOver(const Product& product, const Offer& offer, const std::string& file, std::string* why) override;
    std::string replace(const Product& product, const Offer& offer, const std::string& file, std::string failed,
                        bool* restart) override;

protected:
    std::string kindRefusal(bool msi) const override;

private:
    std::string install(const base::Version& version, bool* restart) const; // "" or why not
};

} // namespace updraft::legacy
