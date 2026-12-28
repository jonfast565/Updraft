// +--------------------------------------------------------------------------------------------------+
// | File:        KwinInput.h                                                                         |
// | Description: KWin without a graphics device shares no screen, so its portal cannot start a       |
// |              session.                                                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "linux/Bus.h"
#include "linux/EisInput.h"

#include "updraft/desk/Desktop.h"
#include "updraft/desk/HeldInput.h"
#include "updraft/desk/KeyMap.h"

#include <cstdlib>

// KWin without a graphics device shares no screen, so its portal cannot start a session. This tries Updraft's EisInput
// against KWin all the same, on the connection KWin gives its portal. No picture, no dialog; for the tests only.
class KwinInput final : public updraft::desk::Desktop
{
    using InputEvent = updraft::desk::InputEvent;

public:
    std::string backend() const override { return "kwin-eis"; }

    updraft::desk::Permissions permissions() override { return {}; }

    updraft::desk::SessionState sessionState() override { return updraft::desk::SessionState::Active; }

    bool open(updraft::desk::Scope, std::string* err) override
    {
        m_bus = updraft::desk::Bus::open({}, err);

        if (!m_bus)
        {
            return false;
        }

        auto answer = m_bus->call("org.kde.KWin", "/org/kde/KWin/EIS/RemoteDesktop", "org.kde.KWin.EIS.RemoteDesktop",
                                  "connectToEIS", { std::int32_t(3) });

        if (!answer.ok || answer.message.fds.empty())
        {
            *err = "connectToEIS: " + answer.error;

            return false;
        }

        m_input = updraft::desk::EisInput::connect(std::move(answer.message.fds.front()), err);
        return m_input != nullptr;
    }

    void close() override
    {
        releaseAll();
        m_input.reset();
        m_bus.reset();
    }

    std::vector<updraft::desk::Display> displays() override { return {}; }

    bool startCapture(int, int, FrameSink, std::string* err) override
    {
        *err = "no picture here";

        return false;
    }

    void stopCapture() override {}

    bool inject(const InputEvent& e, std::string* err) override
    {
        if (!m_input)
        {
            *err = "closed";

            return false;
        }

        if (!post(e, err))
        {
            return false;
        }

        m_held.note(e);
        return true;
    }

    void releaseAll() override
    {
        std::string ignored;
        for (const InputEvent& e : m_held.takeReleases())
        {
            if (m_input)
            {
                post(e, &ignored);
            }
        }
    }

private:
    bool post(const InputEvent& e, std::string* err)
    {
        static constexpr int kButtons[] = { 0x110, 0x111, 0x112, 0x116, 0x115 };
        switch (e.kind)
        {
        case InputEvent::Kind::Move:
        {
            updraft::desk::PortalStream stream;

            if (const char* id = std::getenv("KWIN_MAPPING"))
            {
                stream.mapping = id;
            }

            return m_input->move(stream, e.x, e.y, err);
        }
        case InputEvent::Kind::Button:
            return m_input->button(kButtons[int(e.button)], e.down, err);
        case InputEvent::Kind::Scroll:
            return m_input->scroll(int(e.dx), int(e.dy), err);
        case InputEvent::Kind::Key:
            return m_input->key(*updraft::desk::KeyMap::evdev(e.usage), e.down, err);
        case InputEvent::Kind::Text:
            return m_input->type(e.text, err);
        }

        return false;
    }

    std::unique_ptr<updraft::desk::Bus> m_bus;
    std::unique_ptr<updraft::desk::EisInput> m_input;
    updraft::desk::HeldInput m_held;
};
