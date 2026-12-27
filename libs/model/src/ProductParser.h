// +--------------------------------------------------------------------------------------------------+
// | File:        ProductParser.h                                                                     |
// | Description: The parse of one product; any problem names its place and rejects the whole policy. |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/model/ProductPolicy.h"

namespace updraft
{

// The parse of one product; any problem names its place and rejects the whole policy.
class ProductParser
{
public:
    explicit ProductParser(std::string name)
        : m_name(std::move(name))
    {}

    const std::string& error() const { return m_error; }

    std::optional<ProductPolicy> parse(const base::Json& po);

private:
    bool fail(const std::string& where, const std::string& why)
    {
        m_error = m_name + where + ": " + why;
        return false;
    }

    bool channels(const base::Json& o, ProductPolicy* pp);

    bool recalled(const base::Json& a, ProductPolicy* pp);

    bool schedules(const base::Json& o, ProductPolicy* pp);

    bool pins(const base::Json& o, ProductPolicy* pp);

    bool overridesOf(const std::string& platform, const base::Json& channels, ProductPolicy* pp);
    bool overrides(const base::Json& o, ProductPolicy* pp);

    std::string m_name;
    std::string m_error;
};

} // namespace updraft
