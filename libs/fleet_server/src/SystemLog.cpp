#include "SystemLog.h"

#ifndef _WIN32
#include <syslog.h>
#endif

#ifdef _WIN32
bool SystemLog::available()
{
    return false;
}

void SystemLog::write(const std::string&) {}
#else
bool SystemLog::available()
{
    return true;
}

void SystemLog::write(const std::string& line)
{
    static const bool opened = []
    {
        openlog("updraftfleetd", LOG_PID, LOG_DAEMON);
        return true;
    }();
    if (opened)
    {
        syslog(LOG_NOTICE, "%s", line.c_str()); // the line is data, never a format
    }
}
#endif
