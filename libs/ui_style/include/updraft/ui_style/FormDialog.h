#pragma once
#include "updraft/ui_style/Export.h"
#include "updraft/ui_style/FieldCheck.h"

#include <QDialog>

class QDialogButtonBox;
class QFormLayout;
class QLineEdit;
class QPushButton;
class QVBoxLayout;

namespace updraft::ui_style {

// The frame of every form dialog: fields, the reason the button waits, and the platform's own button order.
class UPDRAFT_UI_STYLE_EXPORT FormDialog : public QDialog {
    Q_OBJECT
public:
    FormDialog(const QString &title, const QString &verb, QWidget *parent = nullptr);   // `verb` names the button ("Save")
    QFormLayout *form() const { return m_form; }
    QVBoxLayout *body() const { return m_body; }          // above the form's end, for anything that is not a row
    QPushButton *acceptButton() const { return m_accept; }
    QDialogButtonBox *buttons() const { return m_buttons; }
    FormChecks *checks() const { return m_checks; }
    FieldCheck *addField(const QString &label, QWidget *field, FieldCheck::Check check);   // names the field too

protected:
    void changeEvent(QEvent *e) override;

private:
    QVBoxLayout *m_body;
    QFormLayout *m_form;
    QDialogButtonBox *m_buttons;
    QPushButton *m_accept;
    FormChecks *m_checks;
};

// Asks before something that is lost for good or reaches many machines.
class UPDRAFT_UI_STYLE_EXPORT Confirm {
public:
    // Cancel is the default; the other button is named by what it does.
    static bool lossy(QWidget *parent, const QString &question, const QString &consequence, const QString &verb);
};

// "This reaches 40 machines. Type 40 to go on:"
class UPDRAFT_UI_STYLE_EXPORT CountField : public QWidget {
    Q_OBJECT
public:
    explicit CountField(QWidget *parent = nullptr);
    void ask(int machines);   // forgets what was typed when the number changes
    bool matches() const;
    QLineEdit *edit() const { return m_edit; }

signals:
    void changed();

private:
    QLabel *m_words;
    QLineEdit *m_edit;
    int m_count = 0;
};

} // namespace updraft::ui_style
