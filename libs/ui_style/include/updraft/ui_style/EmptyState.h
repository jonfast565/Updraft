#pragma once
#include "updraft/ui_style/Export.h"
#include "updraft/ui_style/Icons.h"

#include <QLabel>
#include <QPushButton>
#include <QStackedWidget>
#include <QWidget>

namespace updraft::ui_style {

// A round glyph, a bold title and one muted line, optionally with one button.
class UPDRAFT_UI_STYLE_EXPORT EmptyState : public QWidget {
    Q_OBJECT
public:
    EmptyState(Glyph glyph, const QString &title, const QString &text, const QString &action = {}, QWidget *parent = nullptr);
    QPushButton *button() const { return m_button; }   // nullptr without an action
    QString title() const { return m_title->text(); }
    void setTexts(const QString &title, const QString &text);

protected:
    void changeEvent(QEvent *e) override;

private:
    void refreshIcon();
    Glyph m_glyph;
    QLabel *m_icon, *m_title, *m_text;
    QPushButton *m_button = nullptr;
};

// A list and what stands in its place when it has no rows, so "nothing yet" is never confused with "still loading",
// "nothing matches the filter" or "it could not be read".
class UPDRAFT_UI_STYLE_EXPORT ListStates : public QStackedWidget {
    Q_OBJECT
public:
    enum class State { List, Loading, Empty, NoMatch, Failed };
    ListStates(QWidget *list, EmptyState *empty, QWidget *parent = nullptr);
    void setState(State s, const QString &why = {});   // `why` is the reason of a failure
    State state() const { return m_state; }
    EmptyState *empty() const { return m_empty; }

signals:
    void clearFilters();
    void tryAgain();

private:
    EmptyState *m_empty, *m_loading, *m_noMatch, *m_failed;
    State m_state = State::Loading;
};

} // namespace updraft::ui_style
