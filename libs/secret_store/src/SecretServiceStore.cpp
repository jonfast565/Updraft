// The freedesktop Secret Service (GNOME Keyring, KWallet) through libsecret, loaded at run time so nothing depends on it:
// a server or a minimal desktop has none, and the store is then in memory. Written, not verified.
#include "updraft/secret_store/SecretStore.h"

#include <dlfcn.h>

namespace updraft::secret_store
{

namespace
{

// libsecret-1's stable C interface, as in secret-schema.h and secret-password.h.
struct Schema
{
    const char* name;
    int flags;

    struct
    {
        const char* name;
        int type;
    } attributes[32];

    int reserved;
    void *reserved1, *reserved2, *reserved3, *reserved4, *reserved5, *reserved6, *reserved7;
};

struct GErrorHead
{
    unsigned domain;
    int code;
    char* message;
};

class SecretServiceStore final : public SecretStore
{
public:
    using Store = int (*)(const Schema*, const char* collection, const char* label, const char* password,
                          void* cancellable, GErrorHead**, ...);
    using Lookup = char* (*)(const Schema*, void* cancellable, GErrorHead**, ...);
    using Clear = int (*)(const Schema*, void* cancellable, GErrorHead**, ...);
    using Free = void (*)(char*);
    using FreeError = void (*)(GErrorHead*);

    // Null without the library or without a service that answers.
    static std::unique_ptr<SecretStore> open()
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

    Answer read(const std::string& name) override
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

    bool keep(const std::string& name, const std::string& secret, const std::string& label) override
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

    bool remove(const std::string& name) override
    {
        GErrorHead* e = nullptr;
        m_clear(schema(), nullptr, &e, "server", name.c_str(), nullptr); // says nothing when there was none

        if (e)
        {
            m_freeError(e);
        }

        return !e;
    }

    bool persistent() const override { return true; }

    std::string describe() const override { return "the desktop's keyring (Secret Service)"; }

private:
    static const Schema* schema()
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

    bool answers() // a lookup that finds nothing is an answer; no service on the bus is an error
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

    Store m_store = nullptr;
    Lookup m_lookup = nullptr;
    Clear m_clear = nullptr;
    Free m_free = nullptr;
    FreeError m_freeError = nullptr;
};

} // namespace

std::unique_ptr<SecretStore> SecretStore::native()
{
    return SecretServiceStore::open();
}

} // namespace updraft::secret_store
