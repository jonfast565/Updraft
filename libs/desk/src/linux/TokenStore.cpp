#include "TokenStore.h"

#include "updraft/base/Fs.h"

namespace updraft::desk
{

using base::Json;

Json TokenStore::all() const
{
    const auto text = base::Fs::readFile(m_file, 64 * 1024);
    const auto parsed = text ? Json::parse(*text) : std::nullopt;

    return parsed && parsed->isObject() ? *parsed : Json(Json::Object{});
}

std::string TokenStore::load(Scope scope) const
{
    return all()[fleet::DesktopGrant::scopeName(scope)].asString();
}

void TokenStore::save(Scope scope, const std::string& token) const
{
    Json json = all();
    const std::string key = fleet::DesktopGrant::scopeName(scope);

    if (token.empty() && !json.erase(key))
    {
        return;
    }

    if (!token.empty())
    {
        json.set(key, token);
    }

    base::Fs::makeDirs(base::Fs::utf8(base::Fs::path(m_file).parent_path()));
    base::Fs::writeFileAtomic(m_file, json.dump() + "\n", base::Fs::Access::Private);
}

} // namespace updraft::desk
