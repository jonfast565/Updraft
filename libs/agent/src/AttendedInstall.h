// +--------------------------------------------------------------------------------------------------+
// | File:        AttendedInstall.h                                                                   |
// | Description: A vendor's installer with a window: it was downloaded and waits until somebody at   |
// |              the machine starts it (per-user agent only).                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_config/AgentConfig.h"

#include <memory>
#include <string>

namespace updraft::agent
{

class InstallDesk;
class InstallGrants;
class ProductList;
class ReleaseDesk;
class Voice;

// A vendor's installer with a window: it was downloaded and waits until somebody at the machine starts it (per-user
// agent only).
class AttendedInstall
{
public:
    AttendedInstall(const AgentConfig& config, Voice& voice, const std::unique_ptr<InstallDesk>& installs,
                    const std::unique_ptr<ReleaseDesk>& releases, const ProductList& products,
                    const InstallGrants& grants)
        : m_config(config),
          m_voice(voice),
          m_installs(installs),
          m_releases(releases),
          m_products(products),
          m_grants(grants)
    {}

    bool launch(const std::string& product, const std::string& version, std::string* err);

private:
    const AgentConfig& m_config;
    Voice& m_voice;
    const std::unique_ptr<InstallDesk>& m_installs;
    const std::unique_ptr<ReleaseDesk>& m_releases;
    const ProductList& m_products;
    const InstallGrants& m_grants;
};

} // namespace updraft::agent
