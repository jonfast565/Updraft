#include "Company.h"

#include "updraft/accounts/Role.h"
#include "updraft/accounts/SsoConfig.h"
#include "updraft/publish/PolicyEditor.h"

#include <QClipboard>
#include <QtQml/qqmlregistration.h>

using namespace updraft;

accounts::SsoConfig Company::config()
{
    accounts::SsoConfig c;
    c.name = "Example Corp";
    c.issuer = idp.issuer();
    c.clientId = "updraft";
    c.allowLoopbackHttp = true;

    c.groupRoles =
    {
        {
            "staff",
            accounts::Role::Viewer
        }
    };

    return c;
}
