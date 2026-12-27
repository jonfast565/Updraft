// +--------------------------------------------------------------------------------------------------+
// | File:        QtJson.h                                                                            |
// | Description: Converts between base::Json and Qt's JSON types, for code that still holds QJson*;  |
// |              goes away as callers move to base::Json.                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"

#include <QByteArray>
#include <QJsonArray>
#include <QJsonObject>
#include <QJsonValue>

#include <optional>

namespace updraft
{

// Converts between base::Json and Qt's JSON types, for code that still holds QJson*; goes away as callers move
// to base::Json.
class QtJson
{
public:
    static base::Json fromQt(const QJsonValue& v)
    {
        switch (v.type())
        {
        case QJsonValue::Bool:
            return base::Json(v.toBool());
        case QJsonValue::Double:
            return base::Json(v.toDouble());
        case QJsonValue::String:
            return base::Json(v.toString().toStdString());
        case QJsonValue::Array:
        {
            base::Json::Array a;

            for (const QJsonValue& e : v.toArray())
            {
                a.push_back(fromQt(e));
            }

            return base::Json(std::move(a));
        }
        case QJsonValue::Object:
        {
            base::Json::Object o;

            const QJsonObject src = v.toObject();
            for (auto it = src.begin(); it != src.end(); ++it)
            {
                o[it.key().toStdString()] = fromQt(it.value());
            }

            return base::Json(std::move(o));
        }
        default:
            return base::Json();
        }
    }

    static QJsonValue toQt(const base::Json& j)
    {
        switch (j.type())
        {
        case base::Json::Type::Bool:
            return j.asBool();
        case base::Json::Type::Number:
            return j.asNumber();
        case base::Json::Type::String:
            return QString::fromStdString(j.asString());
        case base::Json::Type::Array:
        {
            QJsonArray a;

            for (const base::Json& e : j.array())
            {
                a.append(toQt(e));
            }

            return a;
        }
        case base::Json::Type::Object:
        {
            QJsonObject o;

            for (const auto& [k, v] : j.object())
            {
                o.insert(QString::fromStdString(k), toQt(v));
            }

            return o;
        }
        default:
            return QJsonValue();
        }
    }

    static std::optional<base::Json> parse(const QByteArray& text, QString* err = nullptr)
    {
        std::string why;
        auto j = base::Json::parse(std::string_view(text.constData(), size_t(text.size())), &why);

        if (!j && err)
        {
            *err = QString::fromStdString(why);
        }

        return j;
    }
};

} // namespace updraft
