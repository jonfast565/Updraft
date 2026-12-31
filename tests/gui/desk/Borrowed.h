// +--------------------------------------------------------------------------------------------------+
// | File:        Borrowed.h                                                                          |
// | Description: The controller owns its desktop; this one only passes everything on to the rig's.   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/desk/TestDesktop.h"

#include <cmath>
#include <cstring>

using namespace updraft;

// The controller owns its desktop; this one only passes everything on to the rig's.
class Borrowed final : public desk::Desktop
{
public:
    explicit Borrowed(desk::TestDesktop& d)
        : m_d(d)
    {}

    std::string backend() const override { return called.empty() ? m_d.backend() : called; }

    static inline std::string called; // another name for a test that needs one

    desk::Permissions permissions() override { return m_d.permissions(); }

    desk::SessionState sessionState() override { return m_d.sessionState(); }

    bool open(desk::Scope s, std::string* err) override { return m_d.open(s, err); }

    void interrupt() override { m_d.interrupt(); }

    void close() override { m_d.close(); }

    std::vector<desk::Display> displays() override { return m_d.displays(); }

    bool startCapture(int display, int fps, FrameSink sink, std::string* err) override
    {
        return m_d.startCapture(display, fps, std::move(sink), err);
    }

    void stopCapture() override { m_d.stopCapture(); }

    bool inject(const desk::InputEvent& e, std::string* err) override { return m_d.inject(e, err); }

    void releaseAll() override { m_d.releaseAll(); }

    desk::Clock::time_point lastLocalInput() override { return m_d.lastLocalInput(); }

    desk::LocalInput holdLocal(bool on) override { return m_d.holdLocal(on); }

    void onEnded(EndedFn f) override { m_d.onEnded(std::move(f)); }

private:
    desk::TestDesktop& m_d;
};
