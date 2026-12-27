// The freedesktop Secret Service (GNOME Keyring, KWallet) through libsecret, loaded at run time so nothing depends on
// it: a server or a minimal desktop has none, and the store is then in memory. Written, not verified.
#include "SecretServiceStore.h"

#include "GErrorHead.h"
#include "Schema.h"
#include "updraft/secret_store/SecretStore.h"

#include <dlfcn.h>

namespace updraft::secret_store
{

std::unique_ptr<SecretStore> SecretServiceStore::open()
{
    void* lib = dlopen("libsecret-1.so.0", RTLD_NOW | RTLD_LOCAL);

    if (!lib)
    {
        return nullptr;
    }

    auto s = std::make_unique<SecretServiceStore>();
    s->m_store = reinterpret_cast<Store>(dlsym(lib, "secret_password_store_sync"));
    s->m_lookup = reinterpret_cast<Lookup>(dlsym(lib, "secret_password_lookup_sync"));
    s->m_clear = reinterpret_cast<Clear>(dlsym(lib, "secret_password_clear_sync"));
    s->m_free = reinterpret_cast<Free>(dlsym(lib, "secret_password_free"));
    s->m_freeError = reinterpret_cast<FreeError>(dlsym(lib, "g_error_free")); // glib, which libsecret brings along

    const bool whole = s->m_store && s->m_lookup && s->m_clear && s->m_free && s->m_freeError;
    if (!whole || !s->answers())
    {
        return nullptr;
    }

    return s;
}

SecretServiceStore::Answer SecretServiceStore::read(const std::string& name)
{
    GErrorHead* e = nullptr;
    char* p = m_lookup(schema(), nullptr, &e, "server", name.c_str(), nullptr);
    const bool refused = e != nullptr;

    if (e)
    {
        m_freeError(e);
    }

    if (!p)
    {
        return { std::nullopt, refused };
    }

    std::string out(p);
    m_free(p);
    return { std::move(out) };
}

bool SecretServiceStore::keep(const std::string& name, const std::string& secret, const std::string& label)
{
    GErrorHead* e = nullptr;
    const int ok =
        m_store(schema(), "default", label.c_str(), secret.c_str(), nullptr, &e, "server", name.c_str(), nullptr);

    if (e)
    {
        m_freeError(e);
    }

    return ok != 0 && !e;
}

bool SecretServiceStore::remove(const std::string& name)
{
    GErrorHead* e = nullptr;
    m_clear(schema(), nullptr, &e, "server", name.c_str(), nullptr); // says nothing when there was none

    if (e)
    {
        m_freeError(e);
    }

    return !e;
}

const Schema* SecretServiceStore::schema()
{
    static const Schema s = []
    {
        Schema x{};
        x.name = "io.updraft.fleet";
        x.attributes[0] = { "server", 0 }; // a string
        return x;
    }();
    return &s;
}

bool SecretServiceStore::answers()
{
    GErrorHead* e = nullptr;

    char* p = m_lookup(schema(), nullptr, &e, "server", "", nullptr);
    if (p)
    {
        m_free(p);
    }

    const bool ok = !e;

    if (e)
    {
        m_freeError(e);
    }

    return ok;
}

std::unique_ptr<SecretStore> SecretStore::native()
{
    return SecretServiceStore::open();
}

} // namespace updraft::secret_store
