// +--------------------------------------------------------------------------------------------------+
// | File:        ComputerWords.h                                                                     |
// | Description: The details of a computer (model: ComputerDetails) as rows of a name and a value,   |
// |              for its own window and the console.                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/ui_style/Export.h"

#include <QCoreApplication>
#include <QJsonObject>
#include <QVariantMap>

namespace updraft::ui_style
{

// The details of a computer (model: ComputerDetails) as rows of a name and a value, for its own window and the console.
class UPDRAFT_UI_STYLE_EXPORT ComputerWords
{
    Q_DECLARE_TR_FUNCTIONS(ComputerWords)
public:
    static QList<QVariantMap> rows(const QJsonObject& computer); // {key, name, value}; only what is known
    static QString searched(const QJsonObject& computer);        // everything a search may find
};

} // namespace updraft::ui_style
