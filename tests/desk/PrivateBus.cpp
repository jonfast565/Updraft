#include "PrivateBus.h"

#include "support/TestUtil.h"
#include "support/Wait.h"

#ifdef UPDRAFT_TEST_DBUS
#include <algorithm>
#include <unistd.h>
#endif
#include <cstring>
#include <filesystem>

using namespace updraft;
#ifdef UPDRAFT_TEST_DBUS
bool PrivateBus::start()
{
    const std::string conf = m_dir.filePath("bus.conf");
    const std::string socket = m_dir.filePath("s");

    test::writeFile(
        conf,
        "<!DOCTYPE busconfig PUBLIC \"-//freedesktop//DTD D-BUS Bus Configuration 1.0//EN\" "
        "\"http://www.freedesktop.org/standards/dbus/1.0/busconfig.dtd\"><busconfig><type>session</type><listen>unix:path=" +
            socket +
            "</listen><auth>EXTERNAL</auth><policy context=\"default\"><allow send_destination=\"*\" eavesdrop=\"true\"/>"
            "<allow eavesdrop=\"true\"/><allow own=\"*\"/></policy></busconfig>");
    m_daemon.start(DBUS_DAEMON, { "--config-file=" + conf, "--nofork", "--nopidfile" });
    address = "unix:path=" + socket;

    const auto done = [&]
    {
        return std::filesystem::exists(socket);
    };

    return m_daemon.waitForStarted() && test::Wait::until(done);
}

#endif
