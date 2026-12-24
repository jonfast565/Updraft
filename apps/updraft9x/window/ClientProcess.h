#pragma once
#include <string>
#include <windows.h>

namespace updraft::win9x {

// The client (updraft9x.exe or updraftnt.exe), started without a window of its own. It does the work, so this program stays responsive.
class ClientProcess {
public:
    explicit ClientProcess(std::string folder) : m_folder(std::move(folder)) {}
    ~ClientProcess() { close(); }
    ClientProcess(const ClientProcess &) = delete;
    ClientProcess &operator=(const ClientProcess &) = delete;

    bool start(const std::string &arguments, std::string *error);
    bool running() const { return m_process != nullptr; }
    bool ended(unsigned long *code);        // true once, when it has ended
    std::string file(const char *name) const;   // a small text file of its folder; "" = not there

private:
    void close();
    std::string m_folder;
    HANDLE m_process = nullptr;
};

} // namespace updraft::win9x
