// +--------------------------------------------------------------------------------------------------+
// | File:        FieldForm.h                                                                         |
// | Description: The properties of one field.                                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/ide_ui/Export.h"
#include "updraft/uds/FormSource.h"

#include <QObject>
#include <QStringList>
#include <QtQml/qqmlregistration.h>

#include <functional>

namespace updraft::ide_ui
{

// The properties of one field. What is typed is judged at once and goes into the script when the property is left; one
// with a problem stays as it was typed until it is right or given up. A choice or a tick goes in at once.
class UPDRAFT_IDE_UI_EXPORT FieldForm : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by PagesDesk")
    Q_PROPERTY(QString kind READ kind NOTIFY changed FINAL)      // "Checkbox"
    Q_PROPERTY(bool editable READ editable NOTIFY changed FINAL) // false: only in the script
    Q_PROPERTY(QString label READ label WRITE setLabel NOTIFY changed FINAL)
    Q_PROPERTY(QString variable READ variable WRITE setVariable NOTIFY changed FINAL)
    Q_PROPERTY(QString standard READ standard WRITE setStandard NOTIFY changed FINAL)
    Q_PROPERTY(QString pattern READ pattern WRITE setPattern NOTIFY changed FINAL)
    Q_PROPERTY(QString choices READ choices WRITE setChoices NOTIFY changed FINAL) // one per line
    Q_PROPERTY(QStringList options READ options NOTIFY changed FINAL)              // to pick the default from
    Q_PROPERTY(int option READ option WRITE setOption NOTIFY changed FINAL)
    Q_PROPERTY(bool on READ on WRITE setOn NOTIFY changed FINAL)
    Q_PROPERTY(bool required READ required WRITE setRequired NOTIFY changed FINAL)
    Q_PROPERTY(QStringList conditions READ conditions NOTIFY changed FINAL) // when it is shown; the first is always
    Q_PROPERTY(int condition READ condition WRITE setCondition NOTIFY changed FINAL)
    Q_PROPERTY(bool isText READ isText NOTIFY changed FINAL)
    Q_PROPERTY(bool isCheck READ isCheck NOTIFY changed FINAL)
    Q_PROPERTY(bool isChoice READ isChoice NOTIFY changed FINAL)
    Q_PROPERTY(QStringList problems READ problems NOTIFY changed FINAL) // by Slot
public:
    enum Slot
    {
        Label,
        Variable,
        Standard,
        Choices,
        Pattern,
        Slots
    };
    Q_ENUM(Slot)
    using Judge = std::function<QString(const uds::FieldIR&)>; // what is wrong with it; "" = nothing
    using Take = std::function<QString(const uds::FieldIR&)>;  // puts it into the script; why not, or ""
    FieldForm(Judge judge, Take take, QObject* parent = nullptr);

    // `same`: it is the field shown before, so what was typed with a problem stays.
    void show(const uds::FormSource::Page* page, int field, bool same);
    static QString kindName(const std::string& kind);

    Q_INVOKABLE bool leave();  // false: the script did not take it
    Q_INVOKABLE void revert(); // to what the script says
    QString giveUp();          // the problem of what was not taken, or ""

    QString kind() const { return kindName(m_was.kind); }

    bool editable() const { return m_editable; }

    QString label() const { return q(m_now.label); }

    void setLabel(const QString& t) { type(Label, &uds::FieldIR::label, t); }

    QString variable() const { return q(m_now.var); }

    void setVariable(const QString& t) { type(Variable, &uds::FieldIR::var, t.trimmed()); }

    QString standard() const { return q(m_now.def); }

    void setStandard(const QString& t) { type(Standard, &uds::FieldIR::def, t); }

    QString pattern() const { return q(m_now.pattern); }

    void setPattern(const QString& t) { type(Pattern, &uds::FieldIR::pattern, t); }

    QString choices() const { return m_choices; }

    void setChoices(const QString& lines);
    QStringList options() const;
    int option() const;
    void setOption(int i);

    bool on() const { return m_now.def == "1"; }

    void setOn(bool on);

    bool required() const { return m_now.required; }

    void setRequired(bool on);

    QStringList conditions() const { return m_conditions; }

    int condition() const;
    void setCondition(int i);

    bool isText() const { return m_was.kind == "text"; }

    bool isCheck() const { return m_was.kind == "check"; }

    bool isChoice() const { return m_was.kind == "combo" || m_was.kind == "radio"; }

    QStringList problems() const { return m_problems; }

signals:
    void changed();

private:
    static QString q(const std::string& s) { return QString::fromStdString(s); }

    static bool same(const uds::FieldIR& a, const uds::FieldIR& b);
    static std::vector<std::string> split(const QString& lines);
    void type(Slot slot, std::string uds::FieldIR::* part, const QString& text);
    void copy(Slot slot, const uds::FieldIR& from, uds::FieldIR* to) const;
    void weigh(Slot slot); // is there something against it?
    void choose(const uds::FieldIR& now);
    bool put(uds::FieldIR next, Slot last);
    Judge m_judge;
    Take m_take;
    // in the script, and as typed
    uds::FieldIR m_was;
    uds::FieldIR m_now;
    QString m_choices;
    // what is said, and the variables
    QStringList m_conditions;
    QStringList m_boxes;
    QStringList m_problems = QStringList(Slots, QString());
    Slot m_last = Label;
    bool m_editable = false;
};

} // namespace updraft::ide_ui
