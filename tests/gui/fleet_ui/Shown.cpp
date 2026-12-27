#include "Shown.h"

#include <QClipboard>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QSignalSpy>
#include <QString>
#include <QtQml/qqmlregistration.h>

using namespace updraft;
using namespace updraft::fleet_ui;

QString Shown::group(const QString& text)
{
    for (const QVariantMap& r : board.groups()->rows())
    {
        if (r["text"].toString().contains(text))
        {
            return r["key"].toString();
        }
    }

    return {};
}
