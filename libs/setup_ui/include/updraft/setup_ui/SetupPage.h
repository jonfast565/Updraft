// +--------------------------------------------------------------------------------------------------+
// | File:        SetupPage.h                                                                         |
// | Description: A page of the wizard: what it says, and whether one may go on from it.              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/setup_ui/Export.h"

#include <QObject>
#include <QtQml/qqmlregistration.h>

namespace updraft::setup_ui
{

// A page of the wizard: what it says, and whether one may go on from it.
class UPDRAFT_SETUP_UI_EXPORT SetupPage : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by SetupWizard")
    Q_PROPERTY(Kind kind READ kind CONSTANT FINAL)
    Q_PROPERTY(QString title READ title NOTIFY changed FINAL)
    Q_PROPERTY(QString words READ words NOTIFY changed FINAL)
public:
    enum Kind
    {
        Welcome,
        License,
        Folder,
        Sections,
        Script,
        Progress,
        Finish
    };
    Q_ENUM(Kind)

    SetupPage(Kind kind, QObject* parent)
        : QObject(parent),
          m_kind(kind)
    {}

    Kind kind() const { return m_kind; }

    virtual QString title() const = 0;

    virtual QString words() const { return {}; } // a line about it, under the title

    virtual QString why() const { return {}; } // one may not go on; "" = one may

    virtual bool busy() const { return false; } // it waits for an answer, so nobody goes back either

    virtual void enter() {} // it comes up

    virtual bool leave() { return why().isEmpty(); } // false: it stays; left() may follow

    virtual void look() {} // the window is used again: the computer may have changed

signals:
    void changed();
    void left();

private:
    Kind m_kind;
};

} // namespace updraft::setup_ui
