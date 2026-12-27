#include "updraft/desk/Backends.h"

#include "HaikuDesktop.h"
#include "updraft/desk/Desktop.h"
#include "updraft/desk/UnsupportedDesktop.h"

#include <Application.h>
#include <Bitmap.h>
#include <File.h>
#include <InterfaceDefs.h>
#include <Message.h>
#include <Roster.h>
#include <Screen.h>
#include <View.h>
#include <cstring>

namespace updraft::desk
{

std::unique_ptr<Desktop> Backends::unattended()
{
    return std::make_unique<UnsupportedDesktop>("unsupported: Haiku has no sign-in screen");
}

std::unique_ptr<Desktop> Backends::make(const std::string&)
{
    if (!be_app)
    {
        return std::make_unique<UnsupportedDesktop>("unsupported: no graphical session");
    }

    return std::make_unique<HaikuDesktop>();
}

} // namespace updraft::desk
