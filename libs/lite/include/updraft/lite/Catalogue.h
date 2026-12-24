#pragma once
#include "updraft/lite/Config.h"
#include "updraft/lite/Export.h"
#include "updraft/lite/Host.h"
#include "updraft/lite/Release.h"
#include "updraft/lite/State.h"
#include "updraft/model/Catalog.h"
#include "updraft/model/Trust.h"

#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>

namespace updraft::lite {

// The fleet's catalogue as this computer has it: the newest signed one, kept beside the state, and which of its packages somebody let in. The
// agent's agent::Catalogue does the same with its database; what counts is said by the model for both.
class UPDRAFT_LITE_EXPORT Catalogue {
public:
    using Save = std::function<bool(std::string *why)>;
    // `machine`: what the trust file calls this computer.
    Catalogue(Host &host, const Config &config, State &state, const Trust &trust, std::string machine, std::string folder, Save save)
        : m_host(host), m_config(config), m_state(state), m_trust(trust), m_machine(std::move(machine)), m_folder(std::move(folder)), m_save(std::move(save)) {}

    void load();                                       // the one kept here, when it is the one accepted last
    std::string fetch();                               // a newer one from the update folder: "" or why it is not used. That there is none is no trouble
    const Catalog *current() const;                    // null without one that counts
    const Catalog::Package *find(std::string_view id) const;
    // What lets this package in, when somebody still does; else nothing, and *why.
    std::optional<Grant> grant(const std::string &id, std::string *why = nullptr) const;

private:
    struct Judged { std::optional<Grant> grant; std::string why; };
    std::string take(const Release::Signed &file);
    std::string keep(const Release::Signed &file) const;
    void judge();                                      // all of them: a withdrawn grant has to be seen to be remembered
    Judged judged(const Catalog::Package &p, const std::set<std::string> &good, State *next);
    std::string path(const char *name) const { return m_host.paths().join(m_folder, name); }

    Host &m_host;
    const Config &m_config;
    State &m_state;
    const Trust &m_trust;
    std::string m_machine, m_folder;
    Save m_save;
    Release::Signed m_file;                            // as it was signed
    std::optional<Catalog> m_catalog;
    std::map<std::string, Judged, std::less<>> m_judged;
};

} // namespace updraft::lite
