// +--------------------------------------------------------------------------------------------------+
// | File:        Gen.h                                                                               |
// | Description: Random text, names and XML trees from a seed, for comparing base with Qt.           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/XmlElement.h"

#include <QRandomGenerator>
#include <doctest/doctest.h>
#include <cmath>
#include <cstring>
#include <QtCore>

class Gen
{
public:
    explicit Gen(quint32 seed)
        : m_rng(seed)
    {}

    std::string text();

    std::string name()
    {
        static const char* names[] = { "a", "key", "string", "dict", "x-y", "n.1", "_u" };

        return names[m_rng.bounded(int(std::size(names)))];
    }

    updraft::base::XmlElement tree(int depth);

private:
    QRandomGenerator m_rng;
};
