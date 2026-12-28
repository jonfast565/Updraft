#include "Form.h"

#include <QClipboard>
#include <QFontInfo>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include <QString>
#include <doctest/doctest.h>
#include <cmath>
#include <cstring>
#include <QtQml/qqmlregistration.h>

Form::Form(const QJsonObject& rule, const QJsonArray& rules)
{
    f.setMachines(
        QJsonDocument::fromJson(
            R"([{"host_groups":["lab"],"facts":{"disk.free_gb":4,"os.version":"macOS 27.2"},"products":[{"product":"acme-app","installed":"1.0.0"}]}])")
            .array());

    const auto now = [this](const QJsonObject& r)
    {
        saved = r;
        return QString();
    };

    f.begin(rule, rules, now);
}
