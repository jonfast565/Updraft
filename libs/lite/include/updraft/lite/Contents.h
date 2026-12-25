#pragma once
#include "updraft/lite/Export.h"
#include "updraft/lite/Progress.h"
#include "updraft/lite/Shelf.h"
#include "updraft/lite/View.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::lite {

// What the small clients' windows show and what can be done in them now. Each window is made of its own system's controls and
// asks here what to put in them, so all of them say and allow the same.
class UPDRAFT_LITE_EXPORT Contents {
public:
    enum class Tab { Updates, Software, History, Computer };
    // From Install on: about the selected product; from Get on: about the selected package of the shelf.
    enum class Action { Check, UpdateAll, Pause, Resume, Install, NextWindow, AtTime, Skip, OfferAgain, Channel, Reinstall, RollBack, Get, Remove, Ask };
    enum class Filter { Everything, Installs, Problems };   // of the history
    static constexpr int kTabs = 4;
    struct Column { const char *title; int percent; };   // of the list's width
    using Row = std::vector<std::string>;                // a text for each column
    struct Detail { View::Tone tone = View::Tone::Neutral; std::string title, text, notes; };
    struct Task { std::vector<std::string> arguments; std::string saying; };   // for the client, and for the status bar

    static const char *name(Tab tab);
    static const std::vector<Column> &columns(Tab tab);

    void show(View view);                      // keeps the selected product
    void read(std::string_view statusIni);     // the same from status.ini; "" = nothing was checked yet
    void busy(const std::string &what);        // "Installing Fonts 2.0"; "" = done
    bool readProgress(std::string_view file);  // the same from a ProgressFile, while it is busy; true when something is new
    Bars &bars() { return m_bars; }
    const Bars &bars() const { return m_bars; }
    bool isBusy() const { return !m_bars.text().empty(); }

    std::vector<Row> rows(Tab tab) const;
    Detail detail(Tab tab = Tab::Updates) const;   // the selected product or package, or why the last thing it did came to nothing
    struct Button { Action action; std::string title; };   // no title: there is nothing to press
    Button mainButton(Tab tab) const;
    Shelf &shelf() { return m_shelf; }
    const Shelf &shelf() const { return m_shelf; }
    void choose(int row);                      // of the shelf
    std::string status() const;                // the status bar...
    const std::string &place() const { return m_view.subtitle; }   // ...and its second part
    bool can(Action action) const;             // nothing while it is busy
    Task task(Action action, const std::string &answer = {}) const;   // `answer`: to its question

    // AtTime, Channel and Ask ask for a line of text, RollBack and Remove for a yes; the others start at once.
    struct Question { std::string title, text, button, answer; bool line = false; };
    // `now` as the client's clock shows it.
    static constexpr std::size_t kMaxLine = 80;
    static constexpr std::size_t kMaxNote = 200;   // characters of an answer; the second for Ask
    std::optional<Question> question(Action action, base::TimePoint now) const;
    // Why an answer cannot be used, "" = it can.
    static std::string problem(Action action, const std::string &answer, base::TimePoint now);
    int ready() const;                         // how many products a person could install now, without the skipped ones
    bool isPaused() const { return m_view.paused; }

    void filter(Filter f) { m_filter = f; }
    Filter filter() const { return m_filter; }
    // Shows only the rows of this tab that have every word. This Computer has none: there is little to look through.
    void seek(Tab tab, const std::string &text);
    const std::string &sought(Tab tab) const;
    static bool canSeek(Tab tab) { return tab != Tab::Computer; }
    std::string narrowed(Tab tab) const;       // "Problems", "Design, Installed": what the filters show of this tab
    std::string copied(int historyRow) const;  // one entry of the history as text; "" = there is none

    int row() const { return m_row; }          // of the Updates tab, among those that are shown
    void select(int row);
    std::string selected() const;              // "" = nothing is

private:
    const View::Software *product() const;
    bool canWithPackage(Action action) const;
    const View::Event *event(int row) const;
    bool passes(const View::Event &e) const;
    static std::string words(const View::Software &s);   // what a search looks in
    static std::string words(const View::Event &e);
    std::vector<const View::Software *> products() const;   // the ones that are shown
    void reselect(const std::string &name);    // or the first, when it is not shown
    View m_view;                               // without its packages: they are on the shelf
    Shelf m_shelf;
    bool m_told = false;                       // the error was seen: something else was chosen since
    Bars m_bars;
    Filter m_filter = Filter::Everything;
    std::string m_sought[kTabs];               // the shelf keeps its own
    int m_row = 0;
};

} // namespace updraft::lite
