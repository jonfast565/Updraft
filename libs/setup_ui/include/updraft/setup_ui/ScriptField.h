// +--------------------------------------------------------------------------------------------------+
// | File:        ScriptField.h                                                                       |
// | Description: One `Field` of a `Page custom`, checked by the script's own rule at every change.   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/setup/SetupSession.h"
#include "updraft/setup_ui/Export.h"

#include <QObject>
#include <QStringList>
#include <QtQml/qqmlregistration.h>

namespace updraft::setup_ui
{

// One `Field` of a `Page custom`, checked by the script's own rule at every change.
class UPDRAFT_SETUP_UI_EXPORT ScriptField : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by ScriptPage")
    Q_PROPERTY(QString var READ var CONSTANT FINAL)
    Q_PROPERTY(Kind kind READ kind CONSTANT FINAL)
    Q_PROPERTY(QString label READ label CONSTANT FINAL)
    Q_PROPERTY(QStringList options READ options CONSTANT FINAL)
    Q_PROPERTY(QString text READ text WRITE setText NOTIFY changed FINAL)
    Q_PROPERTY(bool on READ on WRITE setOn NOTIFY changed FINAL) // a box to tick
    Q_PROPERTY(bool shown READ shown NOTIFY changed FINAL)       // `/if CHECKVAR`
    Q_PROPERTY(QString problem READ problem NOTIFY changed FINAL)
    Q_PROPERTY(QString hint READ hint NOTIFY changed FINAL)
public:
    enum Kind
    {
        Text,
        Check,
        Dir,
        Combo,
        Radio
    };
    Q_ENUM(Kind)
    ScriptField(const setup::SetupSession& session, const uds::FieldIR& ir, QObject* parent);

    QString var() const { return QString::fromStdString(m_ir.var); }

    QString dependsOn() const { return QString::fromStdString(m_ir.showIf); }

    Kind kind() const { return m_kind; }

    QString label() const { return m_label; }

    QStringList options() const { return m_options; }

    QString text() const { return m_text; }

    bool on() const { return m_text == u"1"; }

    bool shown() const { return m_shown; }

    void setText(const QString& text); // by the person

    void setOn(bool on) { setText(on ? QStringLiteral("1") : QStringLiteral("0")); }

    void setLocked(bool locked) { m_locked = locked; } // its answer is being checked elsewhere

    void setShown(bool shown);
    void expandDefault(); // "$INSTDIR/data" as the real folder, unless it was changed
    void touch();         // its problem is no longer news

    QString fault() const; // what is wrong, even if nobody has been in it; "" when it doesn't apply

    QString problem() const { return m_touched ? fault() : QString(); }

    QString hint() const;
    std::string answer() const; // for the session; valid without a fault

signals:
    void changed();
    void edited();

private:
    static Kind kindOf(const std::string& name);
    std::string raw() const;
    void judge();
    const setup::SetupSession& m_session;
    const uds::FieldIR m_ir;
    const Kind m_kind;
    QString m_label;
    QString m_text;
    QStringList m_options;
    QString m_why;
    std::string m_normal;
    bool m_edited = false;
    bool m_touched = false;
    bool m_shown = true;
    bool m_locked = false;
};

} // namespace updraft::setup_ui
