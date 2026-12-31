// +--------------------------------------------------------------------------------------------------+
// | File:        SystemSoftware.h                                                                    |
// | Description: Software of the catalogue that comes from the operating system's package manager.   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/Chosen.h"
#include "updraft/agent_work/PackageJob.h"
#include "updraft/model/Grant.h"
#include "updraft/model/PackageTarget.h"
#include "updraft/rule_lang/Packages.h"

#include <map>
#include <string>

namespace updraft::agent
{

struct SoftwareContext;
class ProductList;
class SoftwareChoices;

// Software of the catalogue that comes from the operating system's package manager.
class SystemSoftware
{
public:
    SystemSoftware(const SoftwareContext& context, ProductList& products, SoftwareChoices& choices)
        : m_context(context),
          m_products(products),
          m_choices(choices)
    {}

    std::string refusal(const Grant& grant) const; // why it can't be installed, "" = it can
    std::string install(const Chosen::Entry& entry, const PackageTarget& target);
    void remove(const std::string& product, const std::string& command);

    // What a package manager says is installed; false: it is no longer one of this machine's.
    bool installed(const std::string& product, const std::string& version);
    void changed(const fleet::Packages& packages, const PackageJob::Result& result);

private:
    void remember(const std::string& product, const std::string& version);
    void rememberAll(const PackageJob::Result& result);
    void rememberPackage(const std::string& package, const std::string& version,
                         const std::map<std::string, std::string>& names);

    const SoftwareContext& m_context;
    ProductList& m_products;
    SoftwareChoices& m_choices;
};

} // namespace updraft::agent
