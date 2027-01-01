// +--------------------------------------------------------------------------------------------------+
// | File:        ClientTask.h                                                                        |
// | Description: updraft-client, started for the window.                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <string>
#include <vector>

#import <Cocoa/Cocoa.h>

namespace updraft::macosx
{

// updraft-client, started for the window. Its folder belongs to root, so Mac OS X asks for an administrator's name and
// password first, in its own dialog; this program never sees them.
class ClientTask
{
public:
    enum class End
    {
        Done,
        Busy,
        Cancelled,
        Failed
    }; // Done: it ran, and status.ini says what came of it

    explicit ClientTask(std::string folder)
        : m_folder(std::move(folder))
    {}

    ~ClientTask() { [m_task release]; }

    ClientTask(const ClientTask&) = delete;
    ClientTask& operator=(const ClientTask&) = delete;

    bool start(const std::vector<std::string>& arguments);

    bool running() const { return m_task && [m_task isRunning]; }

    End finish(std::string* error); // after it stopped running

    int code() const { return m_code; } // then: legacy::Cli::Exit

    bool append(const char* name, const std::string& text) const; // false: this person may not
    std::string file(const char* name) const; // of the client's folder: status.ini, progress.ini; "" = not there

private:
    static std::string text(NSPipe* pipe);
    std::string m_folder;
    NSTask* m_task = nil;
    int m_code = 0;
    bool m_asked = false; // through the password dialog
};

} // namespace updraft::macosx
