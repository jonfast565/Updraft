// +--------------------------------------------------------------------------------------------------+
// | File:        LaunchdPlist.h                                                                      |
// | Description: A launchd property list: Label and ProgramArguments, then whatever `rest` writes    |
// |              into the same dict.                                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <QXmlStreamWriter>
#include <cmath>
#include <QtCore>
#include <functional>
#include <QByteArray>
#include <QString>
#include <QStringList>

namespace reference
{

// A launchd property list: Label and ProgramArguments, then whatever `rest` writes into the same dict.
class LaunchdPlist
{
public:
    static QByteArray build(const QString& label, const QStringList& argv,
                            const std::function<void(QXmlStreamWriter&)>& rest);
};

} // namespace reference
