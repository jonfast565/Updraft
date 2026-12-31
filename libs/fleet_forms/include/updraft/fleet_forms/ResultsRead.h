// +--------------------------------------------------------------------------------------------------+
// | File:        ResultsRead.h                                                                       |
// | Description: What the results views show of a report: which machines, in which groups, and the   |
// |              text for each.                                                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet_forms/Export.h"
#include "updraft/results/Group.h"
#include "updraft/results/ResultFile.h"
#include "updraft/ui_style/Theme.h"

#include <QString>
#include <QStringList>

#include <atomic>
#include <memory>

namespace updraft::fleet_ui
{

// What the results views show of a report: which machines, in which groups, and the text for each. All of it comes from
// machines, so it is without control characters, and it is never markup.
class UPDRAFT_FLEET_FORMS_EXPORT ResultsRead
{
public:
    static constexpr std::size_t kMaxShown = 1024 * 1024; // of one text; the whole of it can be saved
    using Texts = std::shared_ptr<const results::TextStore>;

    struct Filter
    {
        // -1: all
        int state = -1;
        int ring = -1;
        QStringList only; // machine ids; empty = all
        QString find;     // in names and in all output
        results::IgnoreRules ignore;
    };

    struct Answer
    {
        std::vector<std::size_t> which; // indexes into Report::rows
        std::vector<results::Group> groups;
        std::optional<results::ValueTable> table;
    };

    // Reads every text when searching: away from the GUI thread. Null when it was cancelled.
    static std::shared_ptr<Answer> answer(const results::Report& r, const results::TextStore& texts, const Filter& f,
                                          const std::atomic<bool>& cancelled);

    static QString clean(const std::string& s);
    static ui_style::Tone toneOf(results::Row::State s);
    static QString progress(const results::Report& r);
    static ui_style::Tone progressTone(const results::Report& r);
    // Everything there is to say about a machine's output; never "".
    static QString outputOf(const results::Row& row, const results::TextStore* texts);
    // From the largest group's text to this machine's.
    static QString difference(const results::Report& r, const results::Group& largest, const results::Row& row,
                              const results::TextStore* texts);
    static QString named(const QStringList& names); // the first 20
    static QString copied(const results::Report& r, const results::TextStore& texts,
                          const results::ResultFile::Options& o); // for the clipboard
    static QStringList filters();                                 // of a file dialog: text, CSV, JSON
    static results::ResultFile::Format formatOf(const QString& path, const QString& filter);
    // Writes the file; what to say about it.
    static QString save(const QString& path, const results::Report& r, const results::TextStore& texts,
                        const results::ResultFile::Options& o, bool* ok);

private:
    static QString q(const std::string& s);

    static std::vector<std::size_t> candidates(const results::Report& r, const Filter& f);
    static QString shown(const std::string& key, const results::TextStore& texts);
};

} // namespace updraft::fleet_ui
