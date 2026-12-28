// +--------------------------------------------------------------------------------------------------+
// | File:        Gen.h                                                                               |
// | Description: Random INI files, names and other script input from a seed, for comparing uds with  |
// |              Qt.                                                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"

#include <QRandomGenerator>
#include <doctest/doctest.h>
#include <cmath>
#include <cstring>
#include <QtCore>
#include <cstring>
#include <QByteArray>
#include <QString>

class Gen
{
public:
    explicit Gen(quint32 seed)
        : m_r(seed)
    {}

    int below(int n) { return int(m_r.bounded(quint32(n))); }

    template <typename T, std::size_t N>
    const T& pick(const T (&a)[N])
    {
        return a[below(int(N))];
    }

    QByteArray ini();

    QString name()
    {
        static const char* names[] =
        {
            "Main", "main", "MAIN", "Other", "Ä", "ä", "key", "Key", "dup", "a", "ä", "spaced", "new", " main"
        };

        return QString::fromUtf8(pick(names));
    }

    updraft::base::Json json(int depth = 0);

    QString key()
    {
        static const char* k[] = { "a", "b", "c", "é", "Z", "a b", "k1" };

        return QString::fromUtf8(pick(k));
    }

    QString path();

    QString value();

private:
    QRandomGenerator m_r;
};
