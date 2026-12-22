#pragma once
#include "updraft/ui_style/Export.h"

#include <QToolButton>

class QHBoxLayout;

namespace updraft::ui_style {

// A small (i) button that explains the thing beside it: on hover as a tool tip, on click or by keyboard as a bubble that
// stays until it is dismissed. Screens show a few words and keep the explanation here. What a person has to know
// before a dangerous step stays on the screen.
class UPDRAFT_UI_STYLE_EXPORT InfoBubble : public QToolButton {
    Q_OBJECT

public:
    // `about` names the subject for screen readers ("signing"); `text` is shown as it is, without markup.
    InfoBubble(const QString &about, const QString &text, QWidget *parent = nullptr);
    QString explanation() const { return m_text; }
    void setExplanation(const QString &text);
    void open();
    QWidget *bubble() const { return m_bubble; }   // while it is open

    static QHBoxLayout *beside(QWidget *w, InfoBubble *info, bool stretch = false);   // `stretch`: w takes the width
    static QHBoxLayout *beside(QWidget *w, const QString &about, const QString &text, bool stretch = false);

private:
    QString m_text;
    QWidget *m_bubble = nullptr;
};

} // namespace updraft::ui_style
