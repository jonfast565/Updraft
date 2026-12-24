#pragma once
#include "updraft/lite/Export.h"
#include "updraft/lite/Progress.h"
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
    enum class Tab { Updates, History, Computer };
    // From Install on: about the selected product.
    enum class Action { Check, UpdateAll, Pause, Resume, Install, NextWindow, AtTime, Skip, OfferAgain, Channel, Reinstall, RollBack };
    enum class Filter { Everything, Installs, Problems };   // of the history
    static constexpr int kTabs = 3;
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
    Detail detail() const;                     // the selected product, or why nothing could be checked
    std::string status() const;                // the status bar...
    const std::string &place() const { return m_view.subtitle; }   // ...and its second part
    bool can(Action action) const;             // nothing while it is busy
    Task task(Action action, const std::string &answer = {}) const;   // `answer`: to its question

    // AtTime and Channel ask for a line of text, RollBack for a yes; the others start at once.
    struct Question { std::string title, text, button, answer; bool line = false; };
    // `now` as the client's clock shows it.
    std::optional<Question> question(Action action, base::TimePoint now) const;
    // Why an answer cannot be used, "" = it can.
    static std::string problem(Action action, const std::string &answer, base::TimePoint now);
    int ready() const;                         // how many products a person could install now, without the skipped ones
    bool isPaused() const { return m_view.paused; }

    void filter(Filter f) { m_filter = f; }
    Filter filter() const { return m_filter; }
    std::string copied(int historyRow) const;  // one entry of the history as text; "" = there is none

    int row() const { return m_row; }          // of the Updates tab
    void select(int row);
    std::string selected() const;              // "" = nothing is

private:
    const View::Software *product() const;
    View m_view;
    const View::Event *event(int row) const;
    bool passes(const View::Event &e) const;
    Bars m_bars;
    Filter m_filter = Filter::Everything;
    int m_row = 0;
};

} // namespace updraft::lite
