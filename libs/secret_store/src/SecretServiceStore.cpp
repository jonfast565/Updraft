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

    auto store = std::make_unique<SecretServiceStore>();
    store->m_store = reinterpret_cast<Store>(dlsym(lib, "secret_password_store_sync"));
    store->m_lookup = reinterpret_cast<Lookup>(dlsym(lib, "secret_password_lookup_sync"));
    store->m_clear = reinterpret_cast<Clear>(dlsym(lib, "secret_password_clear_sync"));
    store->m_free = reinterpret_cast<Free>(dlsym(lib, "secret_password_free"));
    store->m_freeError = reinterpret_cast<FreeError>(dlsym(lib, "g_error_free")); // glib, which libsecret brings along

    const bool whole = store->m_store && store->m_lookup && store->m_clear && store->m_free && store->m_freeError;
    if (!whole || !store->answers())
    {
        return nullptr;
    }

    return store;
}

SecretServiceStore::Answer SecretServiceStore::read(const std::string& name)
{
    GErrorHead* head = nullptr;
    char* p = m_lookup(schema(), nullptr, &head, "server", name.c_str(), nullptr);
    const bool refused = head != nullptr;

    if (head)
    {
        m_freeError(head);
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
    GErrorHead* head = nullptr;
    const int ok =
        m_store(schema(), "default", label.c_str(), secret.c_str(), nullptr, &head, "server", name.c_str(), nullptr);

    if (head)
    {
        m_freeError(head);
    }

    return ok != 0 && !head;
}

bool SecretServiceStore::remove(const std::string& name)
{
    GErrorHead* head = nullptr;

    m_clear(schema(), nullptr, &head, "server", name.c_str(), nullptr); // says nothing when there was none

    if (head)
    {
        m_freeError(head);
    }

    return !head;
}

const Schema* SecretServiceStore::schema()
{
    static const Schema one = []
    {
        Schema schema{};
        schema.name = "io.updraft.fleet";
        schema.attributes[0] = { "server", 0 }; // a string

        return schema;
    }();

    return &one;
}

bool SecretServiceStore::answers()
{
    GErrorHead* head = nullptr;

    char* p = m_lookup(schema(), nullptr, &head, "server", "", nullptr);
    if (p)
    {
        m_free(p);
    }

    const bool ok = !head;

    if (head)
    {
        m_freeError(head);
    }

    return ok;
}

std::unique_ptr<SecretStore> SecretStore::native()
{
    return SecretServiceStore::open();
}

} // namespace updraft::secret_store
