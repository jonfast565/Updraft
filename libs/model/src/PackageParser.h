// +--------------------------------------------------------------------------------------------------+
// | File:        PackageParser.h                                                                     |
// | Description: The "packages" entry of one package product: plain version strings only, every      |
// |              unknown key refused.                                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/model/PackagePolicy.h"

namespace updraft
{

// The "packages" entry of one package product: plain version strings only, every unknown key refused.
class PackageParser
{
public:
    explicit PackageParser(std::string name)
        : m_name("packages/" + std::move(name))
    {}

    const std::string& error() const { return m_error; }

    std::optional<PackagePolicy> parse(const base::Json& po);

private:
    bool refuse(const std::string& where, const std::string& why)
    {
        m_error = m_name + where + ": " + why;
        return false;
    }

    bool keys(const base::Json& po);

    bool versions(const base::Json& o, const std::string& where, std::map<std::string, std::string>* out);

    bool pins(const base::Json& o, PackagePolicy* pp);

    std::string m_name;
    std::string m_error;
};

} // namespace updraft
