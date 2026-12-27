#include "Company.h"

#include "updraft/accounts/Role.h"
#include "updraft/accounts/SsoConfig.h"
#include "updraft/publish/PolicyEditor.h"

#include <QClipboard>
#include <QtQml/qqmlregistration.h>

using namespace updraft;

accounts::SsoConfig Company::config()
{
    accounts::SsoConfig config;
    config.name = "Example Corp";
    config.issuer = idp.issuer();
    config.clientId = "updraft";
    config.allowLoopbackHttp = true;

    config.groupRoles =
    {
        {
            "staff",
            accounts::Role::Viewer
        }
    };

    return config;
}
