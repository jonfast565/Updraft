#pragma once
#include "updraft/ui_style/Export.h"
#include "updraft/ui_style/Theme.h"

#include <QFrame>
#include <QString>

class QLabel;
class QPushButton;
class QStackedWidget;
class QTabBar;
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

// A state in a word, with a dot in its colour: never the colour alone.
class UPDRAFT_UI_STYLE_EXPORT Badge : public QFrame {
    Q_OBJECT
public:
    explicit Badge(QWidget *parent = nullptr);
    void say(const QString &text, Tone tone);
    QString text() const { return m_text; }
    Tone tone() const { return m_tone; }

protected:
    void changeEvent(QEvent *e) override;

private:
    void restyle();
    QLabel *m_label;
    QString m_text;
    Tone m_tone = Tone::None;
    bool m_queued = false;
};

class UPDRAFT_UI_STYLE_EXPORT Buttons {
public:
    // The one main action of a view: the platform's own default button.
    static QPushButton *primary(QPushButton *b);
};

// The views of a page or a detail pane under the platform's own tabs, without the box QTabWidget draws around them.
class UPDRAFT_UI_STYLE_EXPORT Views : public QWidget {
    Q_OBJECT
public:
    explicit Views(const QString &name, QWidget *parent = nullptr);   // `name` is for screen readers
    int add(QWidget *view, const QString &title);
    void setTitle(int i, const QString &title);
    QString title(int i) const;
    int count() const;
    int current() const;
    void show(int i);
    QTabBar *bar() const { return m_bar; }

signals:
    void changed(int i);

private:
    QTabBar *m_bar;
    QStackedWidget *m_views;
};

class UPDRAFT_UI_STYLE_EXPORT Tables {
public:
    // Read-only, whole rows, no grid, headings at the left; `name` is for screen readers.
    static void prepare(QTableView *t, const QString &name);
};

} // namespace updraft::ui_style
