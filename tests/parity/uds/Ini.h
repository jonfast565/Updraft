// +--------------------------------------------------------------------------------------------------+
// | File:        Ini.h                                                                               |
// | Description: A Qt reference editor of INI files that the standard C++ one has to match.          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QStringList>
#include <doctest/doctest.h>
#include <cmath>
#include <cstring>
#include <QtCore>
#include <optional>
#include <QByteArray>
#include <QString>

namespace reference
{

struct Ini
{
    QStringList lines;
    QString eol = QStringLiteral("\n");

    static Ini parse(const QByteArray& raw);

    QByteArray serialize() const { return (lines.isEmpty() ? QString() : lines.join(eol) + eol).toUtf8(); }

    static bool header(const QString& line, QString* name);

    QPair<int, int> section(const QString& sec) const;

    int findKey(int b, int e, const QString& key) const;

    void set(const QString& sec, const QString& key, const QString& val);

    bool remove(const QString& sec, const QString& key);

    std::optional<QString> get(const QString& sec, const QString& key) const;
};

} // namespace reference
