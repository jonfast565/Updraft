// +--------------------------------------------------------------------------------------------------+
// | File:        WorkWords.h                                                                         |
// | Description: What the agent is doing (its `work` list and the progress of the running install),  |
// |              in words, and what may be asked of it.                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/ui/Export.h"

#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonObject>
#include <QString>

namespace updraft::ui
{

// What the agent is doing (its `work` list and the progress of the running install), in words, and what may be asked of
// it.
class UPDRAFT_UI_EXPORT WorkWords
{
    Q_DECLARE_TR_FUNCTIONS(updraft::ui::WorkWords)
public:
    // All the operations with files there are now.
    struct Files
    {
        int count = 0;
        int running = 0;
        double progress = -1; // 0..1
    };

    static bool isFiles(const QJsonObject& work) { return work.value(u"kind").toString() == u"files"; }

    static Files files(const QJsonArray& work);
    static QString filesLine(const QJsonObject& work); // of one: "12 MiB of 40 MiB, 3 MiB a second, about 0:09 left"

    static bool held(const QJsonObject& work) { return work.value(u"state").toString() == u"paused"; }

    static bool allows(const QJsonObject& work, const QString& op); // op = stop | pause | resume
    static QJsonObject forJob(const QJsonArray& work, int job);     // the entry for an install job, or {}
    // The agent's list, with the running install in it from its first progress on.
    static QJsonArray pieces(const QJsonArray& work, const QJsonObject& progress);
    static QString key(const QJsonObject& work);      // the same work after a refresh
    static QString describe(const QJsonObject& work); // "Update acme-app 2.0.0", "Script from the fleet"
    static QString stateText(const QJsonObject& work);
    static QString phaseName(const QString& phase);
    static QString progressLine(const QJsonObject& progress); // "Installing, step 2 of 5, about 0:41 left"
    static double
    overall(const QJsonObject& progress); // 0..1 of all the installs that follow each other, -1 for a single one
    static QString overallLine(const QJsonObject& progress); // "All packages: 2 of 5"
    static QString stopConsequence(const QJsonObject& work);
    static bool stopped(const QJsonObject& job); // it ended because somebody stopped it, which is no failure
    static QString answerText(const QString& op, const QString& error,
                              bool pending); // the agent's answer, for the user

private:
    static QString action(const QJsonObject& work) { return work.value(u"action").toString(); }

    static QString describeFiles(const QJsonObject& work); // "Receiving report.pdf and 3 more from Anna"
};

} // namespace updraft::ui
