// +--------------------------------------------------------------------------------------------------+
// | File:        ClientProcess.h                                                                     |
// | Description: The client (updraft9x.exe or updraftnt.exe), started without a window of its own.   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <string>
#include <windows.h>

namespace updraft::win9x
{

// The client (updraft9x.exe or updraftnt.exe), started without a window of its own. It does the work, so this program
// stays responsive.
class ClientProcess
{
public:
    explicit ClientProcess(std::string folder)
        : m_folder(std::move(folder))
    {}

    ~ClientProcess() { close(); }

    ClientProcess(const ClientProcess&) = delete;
    ClientProcess& operator=(const ClientProcess&) = delete;

    bool start(const std::string& arguments, std::string* error);

    bool running() const { return m_process != nullptr; }

    bool ended(unsigned long* code); // true once, when it has ended
    void waitFor();                  // its end, which it was asked for, but not for long
    bool mayWork() const;            // this person can change its folder, or it can keep nothing
    bool append(const char* name, const std::string& text) const;
    std::string file(const char* name) const; // a small file of its folder; "" = not there
    static std::string read(const std::string& path);

private:
    void close();
    std::string m_folder;
    HANDLE m_process = nullptr;
};

} // namespace updraft::win9x
