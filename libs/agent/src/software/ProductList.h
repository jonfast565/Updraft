// +--------------------------------------------------------------------------------------------------+
// | File:        ProductList.h                                                                       |
// | Description: What this machine has: the products of agent.json, the agent itself and the other   |
// |              programs of Updraft, what was chosen from the catalogue, and which version of each  |
// |              is here.                                                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_config/ProductConfig.h"
#include "updraft/agent_run/ExternalResult.h"

#include <map>
#include <optional>
#include <string>
#include <vector>

namespace updraft::agent
{

struct SoftwareContext;

// What this machine has: the products of agent.json, the agent itself and the other programs of Updraft, what was
// chosen from the catalogue, and which version of each is here.
class ProductList
{
public:
    explicit ProductList(const SoftwareContext& context)
        : m_context(context)
    {}

    // agent.json's, else one chosen from the catalogue: all() has copies, because a choice can go while they are looked
    // through.
    const ProductConfig* find(const std::string& name) const;
    std::vector<ProductConfig> all() const;
    std::vector<ProductConfig> ofSystem() const; // those from the operating system's package manager
    std::vector<std::string> names() const;
    bool managed(const std::string& name) const; // named in agent.json, or the agent itself
    std::string installed(const std::string& id) const;
    std::string manager() const; // the system's package manager, "" = none is used

    void refresh();                                            // whether the agent keeps itself up to date (OwnUpdate)
    void refreshParts();                                       // the same for the other programs of Updraft (OwnParts)
    std::string platformFor(const std::string& product) const; // which of a release's artifacts is this machine's
    // One that has to be closed before it is replaced, and isn't.
    std::optional<ExternalResult> openProgram(const std::string& product) const;
    bool isInOwnPackage(const std::string& product) const; // Updraft Fleet, before it is there
    const std::string& consoleLacks() const;               // why Updraft Fleet can't be on this computer

    void lookAgain() { m_consoleLacks.reset(); }

    // What the package manager said last of a product.
    std::string& seen(const std::string& product) { return m_seen[product]; }

    void forgetSeen(const std::string& product) { m_seen.erase(product); }

private:
    void noteOwnVersion();
    void notePart(const std::string& id, const std::string& dir, const std::string& version);
    std::optional<ExternalResult> openOwnProgram() const;

    const SoftwareContext& m_context;
    std::optional<ProductConfig> m_own;                // the agent as a product, while it may update itself
    std::map<std::string, ProductConfig> m_parts;      // the other programs of Updraft that are kept up to date here
    std::string m_ownSaid;                             // why it may not, as last logged
    std::map<std::string, std::string> m_seen;         // product -> what the package manager said last
    mutable std::optional<std::string> m_consoleLacks; // as last found out
};

} // namespace updraft::agent
