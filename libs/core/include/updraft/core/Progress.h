#pragma once
// QString spellings of base's progress classes for code that still speaks Qt.
#include "updraft/base/Progress.h"

#include <QString>

namespace updraft {

class ProgressClock : public base::ProgressClock {
public:
    using base::ProgressClock::ProgressClock;
    QString timeText() const { return QString::fromStdString(base::ProgressClock::timeText()); }
};

using base::ProgressThrottle;

class ConsoleProgress : public base::ConsoleProgress {
public:
    using base::ConsoleProgress::ConsoleProgress;
    void update(double fraction, const QString &stage) { base::ConsoleProgress::update(fraction, stage.toStdString()); }
    void note(const QString &line) { base::ConsoleProgress::note(line.toStdString()); }
    QString lastText() const { return QString::fromStdString(base::ConsoleProgress::lastText()); }
};

inline QString formatDuration(double seconds) { return QString::fromStdString(base::ProgressText::duration(seconds)); }
inline QString textProgressBar(double fraction, int width = 30) { return QString::fromStdString(base::ProgressText::bar(fraction, width)); }

} // namespace updraft
