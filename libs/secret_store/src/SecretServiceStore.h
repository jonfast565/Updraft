// +--------------------------------------------------------------------------------------------------+
// | File:        SecretServiceStore.h                                                                |
// | Description: Keeps secrets in a Linux desktop's keyring over the Secret Service, if its library  |
// |              and a service are there.                                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "GErrorHead.h"
#include "Schema.h"
#include "updraft/secret_store/SecretStore.h"

#include <dlfcn.h>

namespace updraft::secret_store
{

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
    static std::unique_ptr<SecretStore> open();

    Answer read(const std::string& name) override;

    bool keep(const std::string& name, const std::string& secret, const std::string& label) override;

    bool remove(const std::string& name) override;

    bool persistent() const override { return true; }

    std::string describe() const override { return "the desktop's keyring (Secret Service)"; }

private:
    static const Schema* schema();

    bool answers(); // a lookup that finds nothing is an answer; no service on the bus is an error

    Store m_store = nullptr;
    Lookup m_lookup = nullptr;
    Clear m_clear = nullptr;
    Free m_free = nullptr;
    FreeError m_freeError = nullptr;
};

} // namespace updraft::secret_store
