// +--------------------------------------------------------------------------------------------------+
// | File:        SentCommand.h                                                                       |
// | Description: A sent command as the server lists it (a row of GET /admin/commands), in words, and |
// |              whether too many machines failed.                                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet_forms/Export.h"

#include <QHash>
#include <QJsonObject>
#include <QString>

namespace updraft::fleet_ui
{

// A sent command as the server lists it (a row of GET /admin/commands), in words, and whether too many machines failed.
class UPDRAFT_FLEET_FORMS_EXPORT SentCommand
{
public:
    static constexpr double kFailureThreshold = 0.2; // 20% of the machines that have answered
    static constexpr int kMinAnswers = 3;            // ...but never on fewer than this many answers

    // failed / (applied + failed); refusals (signature, window, held) are shown but are not the update failing.
    static double failureRate(const QJsonObject& command, int* answers = nullptr);
    static bool tripped(const QJsonObject& command);
    static QString describe(const QJsonObject& command); // "Install acme-app 2.1.0"

private:
    struct Words
    {
        QString text;
        QString field; // of the command, for %1; "" for none
    };

    static const QHash<QString, Words>& words(); // by action, for those that need no more than one field
};

} // namespace updraft::fleet_ui
