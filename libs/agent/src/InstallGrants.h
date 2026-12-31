// +--------------------------------------------------------------------------------------------------+
// | File:        InstallGrants.h                                                                     |
// | Description: Whether a release may be installed here at all: who allowed it, and which licences  |
// |              were accepted.                                                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/model/Artifact.h"
#include "updraft/model/InstallPermit.h"

#include <map>
#include <memory>
#include <set>
#include <string>

namespace updraft::agent
{

class Catalogue;
class ProductList;
class Voice;

// Whether a release may be installed here at all: who allowed it, and which licences were accepted. InstallPermit
// decides; this finds out what it goes by.
class InstallGrants
{
public:
    InstallGrants(const AgentConfig& config, Voice& voice, const std::unique_ptr<Catalogue>& catalogue,
                  const ProductList& products)
        : m_config(config),
          m_voice(voice),
          m_catalogue(catalogue),
          m_products(products)
    {}

    std::string refusal(const std::string& product, const Artifact& art, bool rollback = false) const;
    InstallPermit::Facts facts(const std::string& product, const Artifact& art, bool rollback) const;
    void accept(const std::string& product, const std::string& licence); // by a signed command

private:
    const AgentConfig& m_config;
    Voice& m_voice;
    const std::unique_ptr<Catalogue>& m_catalogue;
    const ProductList& m_products;
    std::map<std::string, std::set<std::string>> m_acceptedLicenses; // product -> licences signed commands accepted
};

} // namespace updraft::agent
