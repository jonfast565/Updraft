// +--------------------------------------------------------------------------------------------------+
// | File:        MacScreen.h                                                                         |
// | Description: The main screen of an old Mac, seen from inside the session of whoever is signed    |
// |              in.                                                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#import <Cocoa/Cocoa.h>

#include "MacInput.h"
#include "Pointer.h"
#include "ScreenSource.h"
#include "updraft/legacy/Screen.h"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

@class ShareBanner;

namespace updraft::macosx
{

// The main screen of an old Mac, seen from inside the session of whoever is signed in.
class MacScreen : public legacy::Screen
{
public:
    MacScreen();
    ~MacScreen() override;

    std::string backend() const override { return "macosx"; }

    std::string problem(bool control) override;
    Answer ask(const Question& question) override;
    void show(const Banner& banner) override;
    void hide() override;
    bool ended() override;
    void idle(int milliseconds) override;
    std::uint64_t milliseconds() const override;
    Shape shape() override;
    const std::uint8_t* rows(int from, int count, int* stride) override;
    bool inject(const desk::InputEvent& event) override;

private:
    static std::string session(); // "", "locked" or "no-user"
    static bool seen();           // since 10.15 a person has to allow it in the system's settings
    void stayAwake();

    static constexpr std::uint64_t kAwake = 30000; // milliseconds

    std::unique_ptr<ScreenSource> m_source;
    Pointer m_pointer;
    MacInput m_input;
    ShareBanner* m_banner;
    std::vector<std::uint8_t> m_rows;
    std::uint64_t m_awake = 0;
};

} // namespace updraft::macosx
