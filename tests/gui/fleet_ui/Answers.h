// +--------------------------------------------------------------------------------------------------+
// | File:        Answers.h                                                                           |
// | Description: Answers the questions of a desk that has no window.                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "../support/QtTestUtil.h"
#include "updraft/fleet_forms/SureQuestion.h"

#include <QMetaProperty>
#include <QList>
#include <QtQml/qqmlregistration.h>

using namespace updraft;
using namespace updraft::fleet_ui;

// Answers the questions of a desk that has no window.
struct Answers
{
    QList<SureQuestion> asked;
    std::function<void()> yes;

    SureQuestion::Ask ask()
    {
        return [this](const SureQuestion& q, std::function<void()> then)
        {
            asked << q;
            yes = std::move(then);
        };
    }
};
