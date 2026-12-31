// +--------------------------------------------------------------------------------------------------+
// | File:        Borrowed.h                                                                          |
// | Description: A desktop that passes every call to a test desktop owned by someone else, so a desk |
// |              helper can be given one.                                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/desk/Desktop.h"
#include "updraft/desk/TestDesktop.h"

#include <cstring>

using namespace updraft;
using namespace updraft::desk;

class Borrowed final : public Desktop
{
public:
    explicit Borrowed(TestDesktop& d)
        : m_d(d)
    {}

    std::string backend() const override { return m_d.backend(); }

    Permissions permissions() override { return m_d.permissions(); }

    SessionState sessionState() override { return m_d.sessionState(); }

    bool open(desk::Scope s, std::string* err) override { return m_d.open(s, err); }

    void close() override { m_d.close(); }

    std::vector<Display> displays() override { return m_d.displays(); }

    bool startCapture(int d, int fps, FrameSink s, std::string* err) override
    {
        return m_d.startCapture(d, fps, std::move(s), err);
    }

    void stopCapture() override { m_d.stopCapture(); }

    bool inject(const InputEvent& e, std::string* err) override { return m_d.inject(e, err); }

    void releaseAll() override { m_d.releaseAll(); }

    void onEnded(EndedFn f) override { m_d.onEnded(std::move(f)); }

private:
    TestDesktop& m_d;
};
