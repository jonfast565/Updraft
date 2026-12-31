// +--------------------------------------------------------------------------------------------------+
// | File:        NoticeLine.h                                                                        |
// | Description: The one message at a time over the pages: what went well goes by itself, what went  |
// |              wrong stays until it is closed.                                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/ui_style/Theme.h"

#include <QString>
#include <QTimer>

namespace updraft::fleet_ui
{

class ConsoleCore;
class ConsoleDesk;

// The one message at a time over the pages: what went well goes by itself, what went wrong stays until it is closed.
class NoticeLine
{
public:
    explicit NoticeLine(ConsoleDesk& desk);

    enum class About
    {
        Nothing,
        Work,
        Connection,
        Session
    };

    struct Message
    {
        QString text;
        ui_style::Tone tone = ui_style::Tone::Neutral;
        About about = About::Nothing;
        QString command = {};
    }; // command: whose results are to come

    const Message& message() const { return m_message; }

    QString action() const; // on its button
    void act();             // what action() says

    void say(const Message& m);
    void offerResults(const QString& command);
    void connection(bool ok, const QString& problem);

private:
    ConsoleDesk& m_desk;
    ConsoleCore* m_core;
    Message m_message;
    QTimer m_goodNews; // takes a success away again
};

} // namespace updraft::fleet_ui
