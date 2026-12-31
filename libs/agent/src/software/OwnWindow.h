// +--------------------------------------------------------------------------------------------------+
// | File:        OwnWindow.h                                                                         |
// | Description: The agent's own window, which closes itself for its update: it is opened again      |
// |              afterwards.                                                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once

#include <chrono>
#include <functional>
#include <string>

namespace updraft::agent
{

struct SoftwareContext;

// The agent's own window, which closes itself for its update: it is opened again afterwards.
class OwnWindow
{
public:
    explicit OwnWindow(const SoftwareContext& context)
        : m_context(context)
    {}

    void bringBack();
    std::chrono::milliseconds checkEvery() const; // how often to look whether an application was closed

    std::chrono::milliseconds usually() const { return m_checkEvery; }

    bool due() const; // it was open when its update came

    void setOpener(std::function<std::string()> open) { m_open = std::move(open); }

    void setCheckEvery(std::chrono::milliseconds every) { m_checkEvery = every; }

private:
    std::string program() const;
    bool waits() const; // it has to close for its update

    const SoftwareContext& m_context;
    std::function<std::string()> m_open; // for whoever is at the screen; "" or why not
    std::chrono::milliseconds m_checkEvery{ 60000 };
};

} // namespace updraft::agent
