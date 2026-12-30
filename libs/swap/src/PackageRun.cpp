#include "PackageRun.h"

#include "DebRun.h"
#include "MsiRun.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Sha256.h"
#include "updraft/base/Text.h"

#include <filesystem>

namespace updraft::selfswap
{

using base::Fs;

std::unique_ptr<PackageRun> PackageRun::of(const SwapDir& dir, const SwapPlan& plan)
{
    if (plan.format == "deb")
    {
        return std::make_unique<DebRun>(dir, plan);
    }

    return std::make_unique<MsiRun>(dir, plan);
}

// Beside the plan, where nobody else can write, and under a name that the installer knows. Checked there, so that
// what was checked is what runs.
std::string PackageRun::copyChecked(const std::string& to) const
{
    std::error_code ec;

    std::filesystem::copy_file(Fs::path(m_plan.package), Fs::path(to),
                               std::filesystem::copy_options::overwrite_existing, ec);

    if (ec)
    {
        return "cannot copy " + m_plan.package + ": " + ec.message();
    }

    const bool same = !m_plan.sha256.empty() &&
                      base::Crypto::toHex(base::Sha256::file(to).value_or("")) == base::Text::lower(m_plan.sha256);

    return same ? std::string() : "the package is not the approved one: refusing it";
}

std::string PackageRun::install(std::vector<std::string>* warnings) const
{
    const std::string file = m_dir.newPackage(m_plan.format);

    if (std::string why = copyChecked(file); !why.empty())
    {
        return why;
    }

    return run(file, m_plan.mode == "downgrade" ? Way::Back : Way::Forward, warnings);
}

// Also right when nothing was changed: the package that is installed already stays as it is.
std::string PackageRun::putBack(std::vector<std::string>* warnings) const
{
    if (!Fs::existsAny(m_dir.previousPackage(m_plan.format)))
    {
        return "the previous version's package was not kept";
    }

    return run(m_dir.previousPackage(m_plan.format), Way::Back, warnings);
}

} // namespace updraft::selfswap
