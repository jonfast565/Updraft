// +--------------------------------------------------------------------------------------------------+
// | File:        RuleFiles.h                                                                         |
// | Description: Compliance rules as a file: read and checked, put in among those there are, and     |
// |              written.                                                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet_forms/SureQuestion.h"

#include <QByteArray>
#include <QJsonArray>
#include <QJsonObject>
#include <QString>

#include <functional>
#include <optional>

namespace updraft::base
{

class Json;

}

namespace updraft::fleet_ui
{

class ConsoleCore;

// Compliance rules as a file: read and checked, put in among those there are, and written.
class RuleFiles
{
public:
    explicit RuleFiles(ConsoleCore* core)
        : m_core(core)
    {}

    static constexpr qint64 kMaxImport = 4 * 1024 * 1024;

    static std::optional<QJsonArray> read(const QByteArray& file,
                                          QString* why); // {"rules": [...]} or the rule language
    // Theirs with ours put in by id. A rule that comes without a fix keeps the one it had.
    static QJsonArray merged(const QJsonArray& theirs, const QJsonArray& ours, int* replaced);

    void take(const QString& path, const SureQuestion::Ask& ask); // asks before it changes anything
    void save(const std::function<QString()>& askPath);
    void copy();

private:
    static std::optional<QJsonArray> rulesOfJson(const base::Json& json, QString* why);
    static std::optional<QJsonArray> rulesOfText(const QByteArray& file, QString* why); // in the rule language
    static void keepActions(const QJsonObject& old, QJsonObject* mine);                 // that `mine` doesn't have

    ConsoleCore* m_core;
};

} // namespace updraft::fleet_ui
