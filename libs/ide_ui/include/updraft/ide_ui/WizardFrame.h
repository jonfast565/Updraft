#pragma once
#include "updraft/ide_ui/Export.h"

#include <QFrame>
#include <QLabel>
#include <QLineEdit>

namespace updraft::ide_ui {

// A page as it stands in the setup wizard: a window on a desk, with its title bar, heading and buttons, so that what is being
// designed can't be taken for the controls of the designer. Only the heading and the content are live.
class UPDRAFT_IDE_UI_EXPORT WizardFrame : public QFrame {
    Q_OBJECT
public:
    WizardFrame(QLineEdit *heading, QWidget *content, QWidget *parent = nullptr);
    void setProgram(const QString &name);
    QString windowText() const { return m_bar->text(); }

protected:
    void changeEvent(QEvent *e) override;

private:
    QWidget *buildBar();
    QWidget *buildHeader(QLineEdit *heading);
    QWidget *buildButtons();
    void restyle();
    QLabel *m_bar;
    bool m_styling = false;
};

} // namespace updraft::ide_ui
