#pragma once
#include "updraft/ide_ui/Export.h"
#include "updraft/ide_ui/FormCanvas.h"
#include "updraft/ide_ui/WizardFrame.h"
#include "updraft/ui_style/Theme.h"

#include <QCheckBox>
#include <QComboBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QStackedWidget>
#include <QToolButton>

#include <memory>

namespace updraft::ide_ui {

// The custom pages of a script, drawn and changed. It holds no script of its own: it reads the one it is given and asks for
// line changes, and is given the changed script back.
class UPDRAFT_IDE_UI_EXPORT FormDesigner : public QWidget {
    Q_OBJECT
public:
    explicit FormDesigner(QWidget *parent = nullptr);
    void setScript(const QString &script);   // stays on the page and field it is on
    bool showLine(int line);                 // whether there is one: the page and field at a line of the script, if there are any
    void commit();                           // takes what is typed in a property that was not left yet

    QComboBox *pages() const { return m_pages; }
    QLineEdit *titleEdit() const { return m_title; }
    FormCanvas *canvas() const { return m_canvas; }
    WizardFrame *wizard() const { return m_wizard; }
    QPushButton *addPageButton() const { return m_addPage; }
    QPushButton *addButton(const QString &kind) const { return findChild<QPushButton *>(QStringLiteral("add-") + kind); }
    QToolButton *upButton() const { return m_up; }
    QToolButton *downButton() const { return m_down; }
    QToolButton *removeButton() const { return m_remove; }
    QLineEdit *labelEdit() const { return m_label; }
    QLineEdit *variableEdit() const { return m_variable; }
    QLineEdit *defaultEdit() const { return m_default; }
    QPlainTextEdit *choicesEdit() const { return m_choices; }
    QCheckBox *requiredBox() const { return m_required; }
    QComboBox *showIfBox() const { return m_showIf; }
    QLineEdit *patternEdit() const { return m_pattern; }
    QLabel *message() const { return m_message; }

signals:
    void changed(const std::vector<updraft::uds::FormSource::Edit> &edits);
    void lineWanted(int line);   // a page or field was picked here

protected:
    bool eventFilter(QObject *watched, QEvent *e) override;

private:
    QWidget *buildPageBar();
    QWidget *buildFieldBar();
    QHBoxLayout *buildFieldHead();
    QWidget *buildProperties();
    const uds::FormSource::Page *page() const;
    const uds::FormSource::Field *field() const;
    void fill();               // everything from the script
    void fillProperties();
    uds::FieldIR typed() const;
    static bool same(const uds::FieldIR &a, const uds::FieldIR &b);
    void applyField();
    bool ask(const uds::FormSource::Change &change);

    std::unique_ptr<uds::FormSource> m_source;
    QString m_script;
    int m_page = -1, m_field = -1;
    bool m_filling = false;
    uds::FieldIR m_shown;      // the properties as they were filled in: only what differs from it was typed
    QStackedWidget *m_stack;
    QComboBox *m_pages;
    QPushButton *m_addPage, *m_addFirst;
    QToolButton *m_removePage, *m_up, *m_down, *m_remove;
    QLineEdit *m_title;
    FormCanvas *m_canvas;
    WizardFrame *m_wizard;
    QWidget *m_fieldBar, *m_properties;
    QLabel *m_about;           // which field the properties are of
    QFormLayout *m_form;
    QLineEdit *m_label, *m_variable, *m_default, *m_pattern;
    QCheckBox *m_on, *m_required;
    QComboBox *m_choice, *m_showIf;
    QPlainTextEdit *m_choices;
    QLabel *m_message;
};

} // namespace updraft::ide_ui
