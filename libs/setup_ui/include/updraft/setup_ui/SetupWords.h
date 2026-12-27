// +--------------------------------------------------------------------------------------------------+
// | File:        SetupWords.h                                                                        |
// | Description: What is said, by what setup was started for.                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/setup/SetupSession.h"
#include "updraft/setup_ui/Export.h"
#include "updraft/setup_ui/Mode.h"

#include <QString>

namespace updraft::setup_ui
{

// What is said, by what setup was started for.
class UPDRAFT_SETUP_UI_EXPORT SetupWords
{
public:
    SetupWords(const setup::SetupSession& session, Mode mode)
        : m_session(&session),
          m_mode(mode)
    {}

    Mode mode() const { return m_mode; }

    QString product() const;
    QString window() const;
    QString headline() const; // of the first page
    QString intro() const;
    QString advice() const;
    QString sections() const;
    QString verb() const; // on the button that starts the run
    QString running() const;
    QString wait() const;
    QString outcome(bool ok) const;
    QString stopQuestion() const;

    static QString q(const std::string& v) { return QString::fromStdString(v); } // the session speaks UTF-8 std strings

    static QString script(const setup::SetupSession& s, const std::string& text) { return q(s.text(text)); }

    static QString bytes(qint64 n);

private:
    QString place() const; // the folder it is installed in
    const setup::SetupSession* m_session;
    Mode m_mode;
};

} // namespace updraft::setup_ui
