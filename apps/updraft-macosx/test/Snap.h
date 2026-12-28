// +--------------------------------------------------------------------------------------------------+
// | File:        Snap.h                                                                              |
// | Description: Drives the old Mac OS X client's window step by step and draws pictures of it for   |
// |              tests.                                                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "../window/Controller.h"
#include "../window/MainView.h"
#include "../window/SettingsPanel.h"
#include "Controller+Snap.h"
#include "ShelfView+Snap.h"

#include <cstdio>
#include <cstdlib>
#include <string>

class Snap
{
public:
    explicit Snap(Controller* controller)
        : m_controller(controller),
          m_view([controller view])
    {}

    bool step(const std::string& step);

    bool set(const std::string& what, const std::string& with, int number);

    void say(const std::string& step) const;

    void draw(const std::string& to, NSView* view);

private:
    void row(int number)
    {
        updraft::legacy::Contents* contents = [m_controller contents];

        [m_view defaultButton] == [[m_view shelf] firstButton] ? contents->choose(number) : contents->select(number);
        [m_view showAll];
    }

    bool shelfStep(const std::string& what, const std::string& with, int number); // what the tab with the software does

    bool program(const std::string& name);

    static NSButton* button(NSView* in, NSString* title);

    bool press(const std::string& with);

    Controller* m_controller;
    MainView* m_view;
    SettingsPanel* m_settings = nil;
};
