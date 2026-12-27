// +--------------------------------------------------------------------------------------------------+
// | File:        UnsupportedDesktop.h                                                                |
// | Description: A desktop that cannot be used here, and why.                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/desk/Desktop.h"
#include "updraft/desk/Display.h"
#include "updraft/desk/InputEvent.h"
#include "updraft/desk/Permissions.h"
#include "updraft/desk/SessionState.h"

#include <string>
#include <vector>

namespace updraft::desk
{

// A desktop that cannot be used here, and why.
class UPDRAFT_DESK_EXPORT UnsupportedDesktop final : public Desktop
{
public:
    explicit UnsupportedDesktop(std::string why)
        : m_why(std::move(why))
    {}

    std::string backend() const override { return "unsupported"; }

    Permissions permissions() override { return { m_why, m_why, false, false }; }

    SessionState sessionState() override { return SessionState::Active; }

    bool open(Scope, std::string* err) override { return fail(err); }

    void close() override {}

    std::vector<Display> displays() override { return {}; }

    bool startCapture(int, int, FrameSink, std::string* err) override { return fail(err); }

    void stopCapture() override {}

    bool inject(const InputEvent&, std::string* err) override { return fail(err); }

    void releaseAll() override {}

private:
    bool fail(std::string* err) const
    {
        if (err)
        {
            *err = m_why;
        }

        return false;
    }

    std::string m_why;
};

} // namespace updraft::desk
