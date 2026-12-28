// +--------------------------------------------------------------------------------------------------+
// | File:        Keyboard.h                                                                          |
// | Description: Haiku: keeps which keys are held and works out what a key writes with the person's  |
// |              own layout.                                                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <OS.h>
#include <InterfaceDefs.h>
#include <Message.h>
#include <View.h>
#include <add-ons/input_server/InputServerDevice.h>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <string>
#include <cstdint>

class Keyboard
{
public:
    static constexpr int kKeys = 128;

    struct Stroke
    {
        std::uint32_t what;
        std::int32_t key;
        std::uint32_t modifiers;
        std::string text;
        std::int32_t raw;
    };

    bool held(int key) const { return m_states[key >> 3] & (1 << (7 - (key & 7))); }

    const std::uint8_t* states() const { return m_states; }

    static constexpr std::size_t kStates = 16;

    void set(int key, bool down)
    {
        const std::uint8_t bit = std::uint8_t(1 << (7 - (key & 7)));

        m_states[key >> 3] = std::uint8_t(down ? m_states[key >> 3] | bit : m_states[key >> 3] & ~bit);
    }

    // The keys that shift are the ones the person's own keyboard layout says; Haiku lets them be exchanged.
    static std::uint32_t modifierOf(const key_map& m, std::uint32_t key);

    static std::uint32_t lockOf(const key_map& m, std::uint32_t key)
    {
        return key == m.caps_key     ? B_CAPS_LOCK
               : key == m.num_key    ? B_NUM_LOCK
               : key == m.scroll_key ? B_SCROLL_LOCK
                                     : 0;
    }

    std::uint32_t modifiers(const key_map& m, std::uint32_t locks) const;

    // What the key writes: `at` is a place in `texts`, where a length comes before the bytes.
    static std::string textAt(const char* texts, std::int32_t at)
    {
        const int length = at >= 0 && texts ? std::uint8_t(texts[at]) : 0;

        return length > 0 && length <= 8 ? std::string(texts + at + 1, std::size_t(length)) : std::string();
    }

    static std::string text(const key_map& m, const char* texts, int key, std::uint32_t modifiers);

private:
    static const std::int32_t* mapFor(const key_map& m, std::uint32_t modifiers);

    std::uint8_t m_states[kStates] = {};
};
