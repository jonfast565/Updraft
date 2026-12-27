// +--------------------------------------------------------------------------------------------------+
// | File:        Catalogue.h                                                                         |
// | Description: The fleet's catalogue as this computer has it, kept beside the state.               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/Config.h"
#include "updraft/legacy/Export.h"
#include "updraft/legacy/Host.h"
#include "updraft/legacy/Release.h"
#include "updraft/legacy/State.h"
#include "updraft/model/Catalog.h"
#include "updraft/model/CatalogKeeper.h"
#include "updraft/model/Grant.h"
#include "updraft/model/Trust.h"

#include <optional>
#include <string>

namespace updraft::legacy
{

// The fleet's catalogue as this computer has it, kept beside the state. What counts is said by CatalogKeeper, as on the
// agent; here is where it comes from and where it is kept.
class UPDRAFT_LEGACY_EXPORT Catalogue
{
public:
    using Save = CatalogKeeper::Save;

    // `machine`: what the trust file calls this computer.
    Catalogue(Host& host, const Config& config, State& state, const Trust& trust, std::string machine,
              std::string folder, Save save)
        : m_host(host),
          m_config(config),
          m_state(state),
          m_trust(trust),
          m_folder(std::move(folder)),
          m_keeper(
              trust,
              [m = std::move(machine)]
              {
                  return m;
              },
              { state.catalogues, state.grants, &state.checked }, std::move(save))
    {}

    void load(); // the one kept here, when it is the one accepted last
    std::string
    fetch();      // a newer one from the update folder: "" or why it is not used. That there is none is no trouble
    void judge(); // the grants once more: needed when the trust file changed

    const Catalog* current() const { return m_keeper.current(); } // null without one that counts

    const Catalog::Package* find(std::string_view id) const { return m_keeper.find(id); }

    // What lets this package in, when somebody still does; else nothing, and *why.
    std::optional<Grant> grant(const std::string& id, std::string* why = nullptr) const
    {
        return m_keeper.grant(id, m_host.now(), why);
    }

    bool withdrawn(const std::string& id) const { return m_keeper.withdrawn(id); }

private:
    std::string take(const Release::Signed& file);

    std::string path(const char* name) const { return m_host.paths().join(m_folder, name); }

    Host& m_host;
    const Config& m_config;
    const State& m_state;
    const Trust& m_trust;
    std::string m_folder;
    CatalogKeeper m_keeper;
    Release::Signed m_file; // as it was signed
};

} // namespace updraft::legacy
