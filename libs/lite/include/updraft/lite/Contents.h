#pragma once
#include "updraft/lite/Export.h"
#include "updraft/lite/View.h"

#include <string>
#include <string_view>
#include <vector>

namespace updraft::lite {

// What the small clients' windows show and what can be done in them now. Each window is made of its own system's controls and
// asks here what to put in them, so all of them say and allow the same.
class UPDRAFT_LITE_EXPORT Contents {
public:
    enum class Tab { Software, History, Agent };
    enum class Action { Check, UpdateAll, Install };   // Install: the selected product
    static constexpr int kTabs = 3;
    struct Column { const char *title; int percent; };   // of the list's width
    using Row = std::vector<std::string>;                // a text for each column
    struct Detail { View::Tone tone = View::Tone::Neutral; std::string title, text, notes; };
    struct Task { std::vector<std::string> arguments; std::string saying; };   // for the client, and for the status bar

    static const char *name(Tab tab);
    static const std::vector<Column> &columns(Tab tab);

    void show(View view);                      // keeps the selected product
    void read(std::string_view statusIni);     // the same from status.ini; "" = nothing was checked yet
    void busy(const std::string &what) { m_busy = what; }   // "Installing Fonts 2.0"; "" = done
    bool isBusy() const { return !m_busy.empty(); }

    std::vector<Row> rows(Tab tab) const;
    Detail detail() const;                     // the selected product, or why nothing could be checked
    std::string status() const;                // the status bar...
    const std::string &place() const { return m_view.subtitle; }   // ...and its second part
    bool can(Action action) const;             // nothing while it is busy
    Task task(Action action) const;

    int row() const { return m_row; }          // of the Software tab
    void select(int row);
    std::string selected() const;              // "" = nothing is

private:
    const View::Software *product() const;
    View m_view;
    std::string m_busy;
    int m_row = 0;
};

} // namespace updraft::lite
