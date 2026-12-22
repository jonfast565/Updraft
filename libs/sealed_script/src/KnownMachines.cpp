#include "updraft/sealed_script/KnownMachines.h"

#include "updraft/base/AppPaths.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Json.h"

#include <filesystem>

namespace updraft::sealed_script {

using base::Crypto;
using base::Fs;
using base::Json;

namespace { constexpr std::int64_t kMaxFile = 8 * 1024 * 1024; }

std::string KnownMachines::defaultFile() { return base::AppPaths::userDataHome() + "/updraft-fleet/machine-keys.json"; }

bool KnownMachines::load(std::string *why)
{
    m_readable = true;
    if (m_file.empty()) return true;
    m_known.clear();
    if (!Fs::existsAny(m_file)) return true;
    std::string err;
    const auto text = Fs::readFile(m_file, kMaxFile, &err);
    const auto doc = text ? Json::parse(*text, &err) : std::nullopt;
    const auto damaged = [&](const std::string &what) { m_known.clear(); m_readable = false; if (why) *why = m_file + ": " + what; return false; };
    if (!doc) return damaged(err);
    if (!doc->isObject() || !(*doc)["machines"].isObject()) return damaged("not a list of machine keys");
    for (const auto &[machine, key] : (*doc)["machines"].object()) {
        const auto raw = Crypto::fromBase64(key.asString(), Crypto::kPublicKeyBytes);
        if (!raw) return damaged("the key of " + machine + " is damaged");
        m_known[machine] = *raw;
    }
    return true;
}

std::string KnownMachines::identity(const std::string &machine) const
{
    const std::string compared = m_compared ? m_compared(machine) : std::string();
    if (!compared.empty()) return compared;
    const auto it = m_known.find(machine);
    return it == m_known.end() ? std::string() : it->second;
}

KnownMachines::Standing KnownMachines::standing(const std::string &machine, const std::string &identity) const
{
    const std::string known = this->identity(machine);
    return known.empty() ? Standing::First : known == identity ? Standing::Known : Standing::Changed;
}

bool KnownMachines::save(std::string *why) const
{
    if (m_file.empty()) return true;
    Json machines = Json::Object{};
    for (const auto &[machine, key] : m_known) machines.set(machine, Crypto::toBase64(key));
    const std::string dir = Fs::utf8(Fs::path(m_file).parent_path());
    if (!Fs::makeDirs(dir)) { if (why) *why = "cannot create " + dir; return false; }
    return Fs::writeFileAtomic(m_file, Json().set("machines", std::move(machines)).dump(2) + "\n", Fs::Access::Private, why);
}

bool KnownMachines::remember(const std::map<std::string, std::string> &identities, std::string *why)
{
    if (!load(why)) return false;   // the other program may have added some since
    bool changed = false;
    for (const auto &[machine, identity] : identities) {
        std::string &known = m_known[machine];
        changed = changed || known != identity;
        known = identity;
    }
    return !changed || save(why);
}

bool KnownMachines::forget(const std::string &machine, std::string *why)
{
    if (!load(why)) return false;
    return m_known.erase(machine) == 0 || save(why);
}

} // namespace updraft::sealed_script
