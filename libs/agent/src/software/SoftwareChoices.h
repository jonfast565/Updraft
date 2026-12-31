// +--------------------------------------------------------------------------------------------------+
// | File:        SoftwareChoices.h                                                                   |
// | Description: What of the catalogue was chosen for this machine, and what became of the last try. |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/Chosen.h"

#include <map>
#include <string>

namespace updraft::agent
{

struct SoftwareContext;
class ProductList;

// What of the catalogue was chosen for this machine, and what became of the last try.
class SoftwareChoices
{
public:
    SoftwareChoices(const SoftwareContext& context, ProductList& products)
        : m_context(context),
          m_products(products)
    {}

    // An install of something the catalogue lets in is a choice of it. "" = it does; no-product, not-granted or
    // system-package.
    std::string refusal(const std::string& product) const;
    std::string choose(const std::string& product, Chosen::By by);
    void refresh(); // names, and where releases come from, may have changed in the catalogue
    void dropUnfinished();
    void forgetFailed(const std::string& product);

    void failed(const std::string& product, const std::string& kind); // install | remove

    void worked(const std::string& product) { m_failed.erase(product); }

    std::string failure(const std::string& product) const; // "" when the last try worked

private:
    const SoftwareContext& m_context;
    ProductList& m_products;
    std::map<std::string, std::string> m_failed; // product -> install | remove, when the last try did not work
};

} // namespace updraft::agent
