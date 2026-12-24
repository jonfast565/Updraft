#pragma once
#include "updraft/ui_style/Export.h"
#include "updraft/ui_style/Theme.h"

#include <QWidget>

#include <functional>

class QVBoxLayout;

namespace updraft::ui_style {

// The one place a window tells the person something. Good news goes away by itself; a problem stays until it is
// dismissed or solved. Messages with the same key replace each other; others are stacked, the newest on top.
class UPDRAFT_UI_STYLE_EXPORT Banner : public QWidget {
    Q_OBJECT
public:
    static constexpr int kMost = 3;
    struct Message {
        QString text;
        Tone tone = Tone::Neutral;
        QString key;                      // "" = the ordinary message
        QString action;                   // a button's text, "" for none
        std::function<void()> act;
    };
    explicit Banner(QWidget *parent = nullptr);
    void say(const Message &m);
    void say(const QString &text, Tone tone = Tone::Neutral) { say({text, tone, {}, {}, {}}); }
    void clear(const QString &key = {});
    QString text() const;                 // the newest message, "" when there is none
    Tone tone() const;
    int count() const { return int(m_rows.size()); }
    void setFadeAfter(int ms) { m_fade = ms; }

private:
    class Row;
    void drop(Row *r);
    QVBoxLayout *m_layout;
    QList<Row *> m_rows;                  // newest first
    int m_fade = 6000;
};

} // namespace updraft::ui_style
