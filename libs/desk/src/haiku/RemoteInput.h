// +--------------------------------------------------------------------------------------------------+
// | File:        RemoteInput.h                                                                       |
// | Description: Haiku: the input server device through which remote keyboard and mouse input        |
// |              arrives.                                                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "InputPost.h"
#include "Keyboard.h"

#include <InterfaceDefs.h>
#include <Message.h>
#include <View.h>
#include <add-ons/input_server/InputServerDevice.h>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <string>

class RemoteInput final : public BInputServerDevice
{
public:
    ~RemoteInput() override { stop(); }

    status_t InitCheck() override
    {
        static char name[] = "Updraft remote control";
        static input_device_ref device = { name, B_UNDEFINED_DEVICE, nullptr };
        static input_device_ref* all[] = { &device, nullptr };

        return RegisterDevices(all);
    }

    status_t Start(const char*, void*) override;

    status_t Stop(const char*, void*) override
    {
        stop();
        return B_OK;
    }

private:
    static constexpr bigtime_t kRepeatAfter = 400000;
    static constexpr bigtime_t kRepeatEvery = 35000;
    static constexpr bigtime_t kLook = 500000;
    static constexpr bigtime_t kDoubleClick = 500000;

    void stop();

    static status_t run(void* self) { return static_cast<RemoteInput*>(self)->serve(); }

    status_t serve();

    static bool alive(team_id team)
    {
        team_info info;

        return get_team_info(team, &info) == B_OK;
    }

    bool holds() const;

    void take(const updraft::desk::InputPost& p);

    BMessage* made(std::uint32_t what) const
    {
        auto* bMessage = new BMessage(what);

        bMessage->AddInt64("when", system_time());
        return bMessage;
    }

    void send(BMessage* m)
    {
        if (EnqueueMessage(m) != B_OK)
        {
            delete m;
        }
    }

    // mouse: 0, 0 is "as far as where it is", a number with a point is a part of the screen, as from a tablet

    void move(float x, float y);

    void button(std::uint32_t bit, bool down);

    void scroll(float dx, float dy);

    struct Map
    {
        key_map* map = nullptr;
        char* texts = nullptr;

        Map() { get_key_map(&map, &texts); }

        ~Map()
        {
            std::free(map);
            std::free(texts);
        }

        Map(const Map&) = delete;
        Map& operator=(const Map&) = delete;
    };

    std::uint32_t modifiers() const
    {
        const Map map;

        return map.map ? m_keys.modifiers(*map.map, m_locks) : m_locks;
    }

    void key(std::int32_t code, bool down);

    void stroke(const key_map& map, const char* texts, int code, bool down, int repeats);

    void again();

    // A character of no key: a key without a number that writes it.
    void text(const std::string& one);

    void releaseAll();

    port_id m_port = -1;
    thread_id m_thread = -1;
    team_id m_owner = -1;
    Keyboard m_keys;
    std::uint32_t m_locks = 0;
    std::uint32_t m_buttons = 0;
    std::uint32_t m_lastButton = 0;
    std::int32_t m_clicks = 0;
    std::int32_t m_repeat = 0;
    std::int32_t m_repeats = 0;
    bigtime_t m_clicked = 0;
    bigtime_t m_repeatAt = 0;
    float m_x = 0;
    float m_y = 0;
    float m_clickX = 0;
    float m_clickY = 0;
};
