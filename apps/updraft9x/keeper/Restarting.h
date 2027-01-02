// +--------------------------------------------------------------------------------------------------+
// | File:        Restarting.h                                                                        |
// | Description: Restarts Windows 95 to Me for the client, which has to be gone by then: Windows     |
// |              never ends a console program by itself, but asks whoever sits there.                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-02                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <string>
#include <windows.h>

namespace updraft::win9x
{

// Restarts Windows 95 to Me for the client, which has to be gone by then: Windows never ends a console program by
// itself, but asks whoever sits there.
class Restarting
{
public:
    explicit Restarting(std::string folder);

    void begin();

    bool isOn() const { return m_looks > 0; }

    void look(); // every second

private:
    static bool isQuiet(); // neither window nor client
    void goOn();

    static constexpr int kQuiet = 3;        // looks in a row: the window may be about to start a client
    static constexpr int kPatience = 60;    // then Windows is asked all the same
    static constexpr int kStaysUp = 5 * 60; // a program held it up, and the client is to say so

    std::string m_folder;
    int m_looks = 0;
    int m_quiet = 0;
    int m_asked = 0;
};

} // namespace updraft::win9x
