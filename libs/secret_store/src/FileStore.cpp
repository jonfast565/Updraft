#include "updraft/secret_store/FileStore.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Json.h"
#include "updraft/base/TrustedPath.h"

namespace updraft::secret_store
{

using base::Fs;
using base::Json;
using base::TrustedPath;

namespace
{

constexpr std::size_t kMaxFile = 1024 * 1024;

}

std::unique_ptr<FileStore> FileStore::open(const std::string& folder, std::string* why)
{
    const auto fail = [why](std::string text)
    {
        *why = std::move(text);

        return nullptr;
    };

    const std::string file = folder + "/secrets.json";

    std::string reason;
    if (!TrustedPath::makePrivateDir(folder, 0700, &reason))
    {
        return fail(folder + ": " + reason);
    }

    if (Fs::existsAny(file) && !TrustedPath::isPrivate(file))
    {
        return fail(file + " can be read by others, so it is no longer secret");
    }

    std::unique_ptr<FileStore> store(new FileStore(file));

    if (!store->load())
    {
        return fail(file + " is damaged");
    }

    return store;
}

std::optional<std::map<std::string, std::string>> FileStore::load() const
{
    std::map<std::string, std::string> all;

    if (!Fs::existsAny(m_file))
    {
        return all;
    }

    const auto bytes = Fs::readFile(m_file, kMaxFile);
    const auto parsed = bytes ? Json::parse(*bytes) : std::nullopt;

    if (!parsed || !parsed->isObject())
    {
        return std::nullopt;
    }

    for (const auto& [name, value] : parsed->object())
    {
        const auto secret = base::Crypto::fromBase64Up(value.asString(), kMaxFile);

        if (!secret)
        {
            return std::nullopt;
        }

        all[name] = *secret;
    }

    return all;
}

bool FileStore::save(const std::map<std::string, std::string>& all) const
{
    Json json
    {
        Json::Object{}
    };

    for (const auto& [name, secret] : all)
    {
        json.set(name, base::Crypto::toBase64(secret));
    }

    return Fs::writeFileAtomic(m_file, json.dump(1) + "\n", Fs::Access::Private, nullptr);
}

SecretStore::Answer FileStore::read(const std::string& name)
{
    const std::lock_guard lock(m_mutex);
    const auto all = load();

    if (!all)
    {
        return { std::nullopt, true };
    }

    const auto it = all->find(name);

    return { it == all->end() ? std::nullopt : std::optional(it->second), false };
}

bool FileStore::keep(const std::string& name, const std::string& secret, const std::string&)
{
    const std::lock_guard lock(m_mutex);
    auto all = load();

    if (!all)
    {
        return false;
    }

    (*all)[name] = secret;
    return save(*all);
}

bool FileStore::remove(const std::string& name)
{
    const std::lock_guard lock(m_mutex);
    auto all = load();

    return all && (all->erase(name) == 0 || save(*all));
}

} // namespace updraft::secret_store
