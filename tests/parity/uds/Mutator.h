// +--------------------------------------------------------------------------------------------------+
// | File:        Mutator.h                                                                           |
// | Description: Script mutations: the byte-level ones every parser fuzz uses, plus edits a script   |
// |              author makes (a word from another script, a line dropped or doubled, a word's case  |
// |              changed) and characters whose case or width trips text code.                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "../support/Corpus.h"
#include "../support/QtFuzzSupport.h"
#include "reference/QtCompiler.h"

#include <QJsonDocument>
#include <QRandomGenerator>
#include <cstring>
#include <cerrno>
#include <cstdlib>
#include <cstdio>
#include <doctest/doctest.h>
#include <cmath>
#include <QtCore>
#include <QStringList>
#include <QString>

using namespace updraft;
using namespace updraft::test::corpus;

// Script mutations: the byte-level ones every parser fuzz uses, plus edits a script author makes (a word from another
// script, a line dropped or doubled, a word's case changed) and characters whose case or width trips text code.
class Mutator
{
public:
    explicit Mutator(const Corpus& c);

    // A third of the time the last edit is on the raw bytes, so invalid UTF-8 reaches the compiler too.
    std::string mutate(QRandomGenerator& rng, const std::string& source) const;

private:
    QString once(QRandomGenerator& rng, const QString& s) const;

    QStringList m_words;
};
