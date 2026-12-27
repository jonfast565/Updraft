// +--------------------------------------------------------------------------------------------------+
// | File:        Company.h                                                                           |
// | Description: Follows a company sign-in as a browser would.                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "../../accounts/AccountsServer.h"
#include "../../accounts/FakeProvider.h"

#include <QClipboard>
#include <QtQml/qqmlregistration.h>

using namespace updraft;

// Follows a company sign-in as a browser would.
struct Company
{
    test::FakeProvider idp;

    explicit Company(test::AccountsServer& s)
        : idp(
              [&s]
              {
                  return s.clock.load();
              })
    {}

    accounts::SsoConfig config();
};
