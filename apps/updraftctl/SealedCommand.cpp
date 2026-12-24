#include "SealedCommand.h"

#include "updraft/base/Text.h"
#include "updraft/fleet/DesktopGrant.h"
#include "updraft/keys/SigningKey.h"

#include <cstdlib>
#include <iostream>

using namespace updraft;
using sealed_script::KnownMachines;
using sealed_script::PageReader;
using sealed_script::Recipients;

std::string SealedCommand::keysFile()
{
    const char *env = std::getenv("UPDRAFT_MACHINE_KEYS");
    return env && *env ? env : KnownMachines::defaultFile();
}

std::optional<SealedCommand> SealedCommand::prepare(const base::Json &machines, const fleet::CommandTarget &target, std::string signingKey, std::string *why)
{
    SealedCommand s;
    s.m_key = std::move(signingKey);
    if (!s.m_known.load(why)) return std::nullopt;
    s.m_to = Recipients::of(machines, target, s.m_known);
    *why = s.m_to.problem();
    if (!s.m_to.changed.empty()) *why += " If so: updraftctl fleet machine-keys --forget " + s.m_to.changed[0].id;
    if (!why->empty()) return std::nullopt;
    for (const Recipients::Machine &m : s.m_to.ready)
        if (s.m_known.standing(m.id, m.card.identity) == KnownMachines::Standing::First)
            std::cerr << "new key for " << m.name << ": " << fleet::MachineKey::fingerprint(m.card.identity) << "  (the machine says it with: updraftd desk-fingerprint)\n";
    return s;
}

fleet::BuiltCommand SealedCommand::seal(fleet::BuiltCommand built) const
{
    return built.command ? sealed_script::ScriptSealer::seal(std::move(*built.command), m_to, m_key) : built;
}

bool SealedCommand::remember(std::string *why) { return m_known.remember(m_to.identities(), why); }

std::string SealedCommand::next(const std::string &server, const std::string &id) const
{
    return "read it with your key: updraftctl fleet results --server " + base::Text::shellQuote(server) + (keys::SigningKey::available({}) ? " " : " --key FILE ") + id;
}

std::shared_ptr<PageReader> SealedCommand::reader(const base::CommandLine &p, std::string *why)
{
    const auto known = std::make_shared<KnownMachines>(keysFile());
    if (!known->load(why)) return nullptr;
    auto reader = std::make_shared<PageReader>([known](const std::string &machine) { return known->identity(machine); });
    if (!keys::SigningKey::available(p.value("key"))) return reader;   // without one it says so when something is encrypted
    std::string problem;
    const auto opening = keys::SigningKey::opening(p.value("key"), &problem);
    if (opening.empty() && p.isSet("key")) { *why = problem; return nullptr; }
    if (!problem.empty()) std::cerr << "note: " << problem << "\n";   // a saved key that is not to be had: only encrypted output needs it
    for (const std::string &key : opening) reader->addKey(key);
    return reader;
}

int SealedCommand::machineKeys(const std::vector<std::string> &args)
{
    base::CommandLine p("updraftctl fleet machine-keys", "The machines' keys this computer knows, for encrypted scripts");
    p.add({"forget", "id", "forget this machine's key: the next one it reports is taken (after it was installed again)", ""});
    std::string why;
    if (!p.parse(args, &why)) { std::cerr << "error: " << why << "\n"; return 2; }
    if (p.helpRequested()) { std::cout << p.helpText(); return 0; }
    KnownMachines known(keysFile());
    if (!known.load(&why)) { std::cerr << "error: " << why << "\n"; return 1; }
    if (!p.isSet("forget")) {
        for (const auto &[machine, identity] : known.all()) std::cout << machine << "  " << fleet::MachineKey::fingerprint(identity) << "\n";
        return 0;
    }
    if (known.identity(p.value("forget")).empty()) { std::cerr << "error: no key is known for that machine\n"; return 1; }
    if (!known.forget(p.value("forget"), &why)) { std::cerr << "error: " << why << "\n"; return 1; }
    return 0;
}
