// +--------------------------------------------------------------------------------------------------+
// | File:        AccountParts.h                                                                      |
// | Description: What the classes behind AccountsApi share.                                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "AccountsOptions.h"
#include "ClientGrants.h"

#include "updraft/accounts/AccessKeyStore.h"
#include "updraft/accounts/AccountAdmin.h"
#include "updraft/accounts/AccountStore.h"
#include "updraft/accounts/PasswordSignIn.h"
#include "updraft/accounts/SignInGuard.h"
#include "updraft/accounts/SsoSignIn.h"

#include <memory>

// What the classes behind AccountsApi share. It owns all of this and outlives them.
struct AccountParts
{
    const AccountsOptions& opt;
    updraft::accounts::AccountStore& store;
    updraft::accounts::AccessKeyStore& keys;
    updraft::accounts::AccountAdmin& admin;
    updraft::accounts::SignInGuard& guard;
    ClientGrants& clients;
    // The two ways in. They are made after the others and go before them, as their workers use the rest.
    const std::unique_ptr<updraft::accounts::PasswordSignIn>& password;
    const std::unique_ptr<updraft::accounts::SsoSignIn>& sso; // null without a provider
};
