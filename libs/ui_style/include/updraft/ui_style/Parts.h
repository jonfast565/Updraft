#pragma once
#include "updraft/ui_style/Export.h"

#include <QFrame>
#include <QString>

class QLabel;
class QPushButton;
class QTableView;
class QVBoxLayout;

namespace updraft::ui_style {

// The headings and hints every screen uses. Plain text: some of it comes from a server or a machine.
class UPDRAFT_UI_STYLE_EXPORT Labels {
public:
    static QLabel *title(const QString &text = {});
    static QLabel *section(const QString &text = {});
    static QLabel *muted(const QString &text = {});
};

// A framed group with an optional heading.
class UPDRAFT_UI_STYLE_EXPORT Card : public QFrame {
    Q_OBJECT
public:
    explicit Card(const QString &title = {}, QWidget *parent = nullptr);
    QVBoxLayout *body() const { return m_body; }

private:
    QVBoxLayout *m_body;
};

class UPDRAFT_UI_STYLE_EXPORT Buttons {
public:
    // The one main action of a view: the platform's own default button.
    static QPushButton *primary(QPushButton *b);
};

class UPDRAFT_UI_STYLE_EXPORT Tables {
public:
    // Read-only, whole rows, no grid, headings at the left; `name` is for screen readers.
    static void prepare(QTableView *t, const QString &name);
};

} // namespace updraft::ui_style
