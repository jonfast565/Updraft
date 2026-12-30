// +--------------------------------------------------------------------------------------------------+
// | File:        Window.h                                                                            |
// | Description: A window of the desktop with icons of the system in it.                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Box.h"

#include <memory>
#include <string>
#include <vector>

namespace updraft::riscos
{

// A window of the desktop with icons of the system in it. Places count from its top left corner.
class Window
{
public:
    enum class Look
    {
        Label,
        Title, // of a group: it covers its line
        Right, // a label that ends where its box does
        Group, // a frame around others
        Well,  // a sunken place for a text
        Button,
        Default, // the button that Return presses
        Tab,
        PopUp, // the button beside a choice
        Check,
        Field,
        Secret,
        Note, // the system's signs of a message
        Warning,
        Error,
        Bar
    };

    struct Style
    {
        std::string title;
        int wide = 0;
        int high = 0;
        Window* inside = nullptr; // of this one: a pane without a frame
        bool scrolls = false;
        int paper = 1; // the desktop's colours: 0 is white, 1 light grey
        bool closes = true;
    };

    explicit Window(Style style);
    virtual ~Window();
    Window(const Window&) = delete;
    Window& operator=(const Window&) = delete;

    static constexpr int kAdjust = 1;
    static constexpr int kMenu = 2;
    static constexpr int kSelect = 4;

    int add(Look look, const Box& at, const std::string& text = {});
    void text(int icon, const std::string& text);
    std::string text(int icon) const;
    void enable(int icon, bool can);
    void select(int icon, bool on); // a tab, or what is ticked
    void show(int icon, bool visible);
    void move(int icon, const Box& at);
    void fill(int bar, const Box& all, int percent); // of a Bar in the Well at this place

    void open();                // in front, in the middle the first time
    void openIn(const Box& at); // a pane, there
    void close();

    bool isOpen() const { return m_open; }

    void size(int high); // how much there is to scroll through
    void force() const;  // draw all of it again
    void force(const Box& at) const;
    void takeKeys(int icon = -1); // into this field, or to the window itself

    bool hasKeys() const;

    void scrollTo(int y, int high); // so that this is visible

    int page() const { return m_seen.high; }

    Window* top() { return m_style.inside ? m_style.inside->top() : this; }

    bool within(const Window* other) const;

    // From the desktop.
    void redraw();
    void reopen(int* block);
    void clickedAt(int x, int y, int button, int icon);
    bool keyed(int code, int icon);

    virtual void closed() { close(); }

    virtual void dropped(const std::string&) {} // a file from the Filer

    // On the screen, where this icon ends: for its menu.
    void corner(int icon, int* x, int* y) const;

protected:
    virtual void draw(const Box&) {} // this part, with write() and picture()

    virtual void clicked(int /*icon*/, int /*button*/, int /*x*/, int /*y*/) {}

    virtual void typed(int /*icon*/) {} // the text of a field is another one

    virtual bool key(int /*code*/) { return false; } // true: it was for us

    // Only in draw().
    static void write(const Box& at, const std::string& text, bool chosen = false, int colour = 7);
    static void picture(const Box& at, void* area, void* sprite);
    static void block(const Box& at, int colour);

private:
    struct Icon
    {
        Look look;
        Box at;
        std::vector<char> text;
        std::string validation;
        bool can = true;
        bool on = false;
        bool visible = true;
    };

    static int pointer(const void* p);

    static unsigned flags(const Icon& icon);
    static const char* validation(Look look);
    void hidden(bool stay) const;
    void change(int icon, unsigned set, unsigned mask) const;
    void put(int* state);

    Style m_style;
    int m_handle = 0;
    int m_high;
    bool m_open = false;
    bool m_placed = false;
    Box m_seen;
    std::vector<std::unique_ptr<Icon>> m_icons; // the Wimp reads their texts from here
};

} // namespace updraft::riscos
