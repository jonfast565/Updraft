// +--------------------------------------------------------------------------------------------------+
// | File:        Working.h                                                                           |
// | Description: Whether something runs that a person waits for: a request, a check, a job on        |
// |              another thread.                                                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/ui_style/Export.h"

#include <QObject>

#include <memory>

namespace updraft::ui_style
{

// Whether something runs that a person waits for: a request, a check, a job on another thread. Every window shows it
// the same way (UWaiting). Whoever starts something holds a mark until it ended, so that nothing can forget to say so.
// For the GUI thread only.
class UPDRAFT_UI_STYLE_EXPORT Working : public QObject
{
    Q_OBJECT
public:
    using Mark = std::shared_ptr<void>;

    static Working* instance();

    Mark begin(); // it runs until the last copy of this is gone; none while something is quiet

    // While one of these is there, what begins is a timer's doing: nobody waits for it, so it isn't shown.
    class UPDRAFT_UI_STYLE_EXPORT Quiet
    {
    public:
        Quiet() { ++instance()->m_quiet; }

        ~Quiet() { --instance()->m_quiet; }

        Quiet(const Quiet&) = delete;
        Quiet& operator=(const Quiet&) = delete;
    };

    bool on() const { return m_marks > 0; }

signals:
    void changed();

private:
    void end();

    int m_marks = 0;
    int m_quiet = 0;
};

} // namespace updraft::ui_style
