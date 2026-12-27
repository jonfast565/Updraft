// +--------------------------------------------------------------------------------------------------+
// | File:        EisInput.h                                                                          |
// | Description: Input through libei, on the connection the RemoteDesktop portal hands out           |
// |              (ConnectToEIS).                                                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Fd.h"
#include "PortalStream.h"

#include <memory>
#include <string>

namespace updraft::desk
{

// Input through libei, on the connection the RemoteDesktop portal hands out (ConnectToEIS).
class EisInput
{
public:
    static std::unique_ptr<EisInput> connect(Fd fd, std::string* err); // waits for the devices, a few seconds at most
    ~EisInput();
    // Codes are evdev's. False with a reason; text the layout has no keys for is refused before any of it is typed.
    bool move(const PortalStream& stream, double x, double y, std::string* err);
    bool button(int code, bool down, std::string* err);
    bool key(int code, bool down, std::string* err);
    bool scroll(int right, int down, std::string* err); // notches
    bool type(const std::string& utf8, std::string* err);

    struct Impl;

private:
    explicit EisInput(std::unique_ptr<Impl> impl);
    std::unique_ptr<Impl> d;
};

} // namespace updraft::desk
