// +--------------------------------------------------------------------------------------------------+
// | File:        RuleForm.h                                                                          |
// | Description: A compliance rule as fields, or as text in the rule language, and what fixes it.    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/code_edit/ScriptDocument.h"
#include "updraft/code_edit/ScriptText.h"
#include "updraft/fleet_forms/Export.h"
#include "updraft/fleet_forms/RowsModel.h"
#include "updraft/rule_lang/Packages.h"
#include "updraft/rule_lang/ResolvedField.h"
#include "updraft/rule_lang/RuleOp.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QJsonValue>

#include <optional>

namespace updraft::fleet_ui
{

// A compliance rule as fields, or as text in the rule language, and what fixes it. Changing between the two writes one
// from the other, or says why that can't be; what was written last is what is saved. Everything is checked as it is
// edited, by the parser the server uses.
class UPDRAFT_FLEET_FORMS_EXPORT RuleForm : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by ComplianceDesk")
    Q_PROPERTY(bool existing READ existing NOTIFY changed FINAL) // its id stays
    Q_PROPERTY(int page READ page WRITE setPage NOTIFY changed FINAL)
    Q_PROPERTY(QString pageProblem READ pageProblem NOTIFY changed
                   FINAL) // why another page was not opened, or the fields aren't there
    Q_PROPERTY(QString title READ title WRITE setTitle NOTIFY changed FINAL)
    Q_PROPERTY(QString titleProblem READ titleProblem NOTIFY changed FINAL)
    Q_PROPERTY(QString id READ id WRITE setId NOTIFY changed FINAL)
    Q_PROPERTY(QString idProblem READ idProblem NOTIFY changed FINAL)
    Q_PROPERTY(QString fact READ fact WRITE setFact NOTIFY changed FINAL)
    Q_PROPERTY(QStringList facts READ facts NOTIFY changed FINAL)
    Q_PROPERTY(QString factProblem READ factProblem NOTIFY changed FINAL)
    Q_PROPERTY(QString factAbout READ factAbout NOTIFY changed FINAL)
    Q_PROPERTY(QStringList ops READ ops NOTIFY changed FINAL)   // those the fact takes
    Q_PROPERTY(int op READ op WRITE setOp NOTIFY changed FINAL) // into ops
    Q_PROPERTY(bool takesValue READ takesValue NOTIFY changed FINAL)
    Q_PROPERTY(bool fixedValues READ fixedValues NOTIFY changed FINAL) // one of `values`, nothing else
    Q_PROPERTY(QStringList values READ values NOTIFY changed FINAL)
    Q_PROPERTY(QString value READ value WRITE setValue NOTIFY changed FINAL)
    Q_PROPERTY(QString valueProblem READ valueProblem NOTIFY changed FINAL)
    Q_PROPERTY(QString unit READ unit NOTIFY changed FINAL)
    Q_PROPERTY(QStringList groups READ groups NOTIFY changed FINAL) // the first is every machine
    Q_PROPERTY(int group READ group WRITE setGroup NOTIFY changed FINAL)
    Q_PROPERTY(QString text READ text WRITE setText NOTIFY changed FINAL)
    Q_PROPERTY(QString textProblem READ textProblem NOTIFY changed FINAL)
    Q_PROPERTY(QStringList fixes READ fixes CONSTANT FINAL)
    Q_PROPERTY(int fix READ fix WRITE setFix NOTIFY changed FINAL)        // into fixes
    Q_PROPERTY(QString fixLanguage READ fixLanguage NOTIFY changed FINAL) // "" when it is an operation on packages
    Q_PROPERTY(bool fixTakesNames READ fixTakesNames NOTIFY changed FINAL)
    Q_PROPERTY(QString fixHint READ fixHint NOTIFY changed FINAL)
    Q_PROPERTY(bool fixKept READ fixKept NOTIFY changed FINAL) // it can't be edited here, and stays as it is
    Q_PROPERTY(QString fixProblem READ fixProblem NOTIFY changed FINAL)
    Q_PROPERTY(updraft::quick_style::PickModel* packages READ packages CONSTANT FINAL)
    Q_PROPERTY(bool shown READ isShown WRITE setShown NOTIFY changed FINAL)     // on a computer that fails it
    Q_PROPERTY(QString advice READ advice WRITE setAdvice NOTIFY changed FINAL) // what to do there
    Q_PROPERTY(QString adviceProblem READ adviceProblem NOTIFY changed FINAL)
    Q_PROPERTY(QString whyNot READ whyNot NOTIFY changed FINAL)
public:
    enum Page
    {
        Fields,
        Text,
        Fix
    };
    Q_ENUM(Page)
    using Save = std::function<QString(const QJsonObject& rule)>; // what is wrong with it, "" when it was taken
    static constexpr int kMaxSeen = 20;                           // values offered for a fact
    explicit RuleForm(QObject* parent = nullptr);
    void begin(const QJsonObject& rule, const QJsonArray& rules, Save save); // an empty rule: a new one
    void setMachines(const QJsonArray& machines);                            // what they report is offered

    bool existing() const { return !m_locked.isEmpty(); }

    int page() const { return m_page; }

    void setPage(int page);
    QString pageProblem() const;

    QString title() const { return m_title; }

    void setTitle(const QString& t);
    QString titleProblem() const;

    QString id() const { return m_id; }

    void setId(const QString& id);
    QString idProblem() const;

    QString fact() const { return m_fact; }

    void setFact(const QString& f);

    QStringList facts() const { return m_facts; }

    QString factProblem() const;
    QString factAbout() const;
    QStringList ops() const;

    int op() const { return int(m_ops.indexOf(m_op)); }

    void setOp(int op);

    bool takesValue() const { return m_op != fleet::RuleOp::Present && m_op != fleet::RuleOp::Absent; }

    bool fixedValues() const;

    QStringList values() const { return m_values; }

    QString value() const { return m_value; }

    void setValue(const QString& v);
    QString valueProblem() const;
    QString unit() const;
    QStringList groups() const;

    int group() const { return m_group.isEmpty() ? 0 : int(m_groups.indexOf(m_group)) + 1; }

    void setGroup(int group);

    QString text() const { return m_text; }

    void setText(const QString& t);

    QString textProblem() const { return m_textProblem; }

    QStringList fixes() const;

    int fix() const { return m_fix; }

    void setFix(int fix);
    QString fixLanguage() const;
    bool fixTakesNames() const;
    QString fixHint() const; // what no name means

    bool fixKept() const { return !m_keptFix.isEmpty(); }

    QString fixProblem() const;

    PickModel* packages() { return &m_packages; }

    bool isShown() const { return m_shown; }

    void setShown(bool on);

    QString advice() const { return m_advice; }

    void setAdvice(const QString& a);
    QString adviceProblem() const;

    QByteArray fixScript() const { return m_script; }

    QString whyNot() const;
    std::optional<QJsonObject> rule(QString* why) const;

    Q_INVOKABLE void showFix(updraft::code_edit::ScriptDocument* in) const; // puts the script there
    Q_INVOKABLE void readFix(updraft::code_edit::ScriptDocument* from);     // it was edited there
    Q_INVOKABLE void save();

    Q_INVOKABLE void close() { m_save = {}; }

    static QString idFrom(const QString& title); // "At least 10 GB free" -> at-least-10-gb-free
    static QString said(const std::string& why); // a parser's reason as a sentence
    static QJsonObject compose(const QString& id, const QString& title, const QString& fact, const QString& op,
                               const QString& value, const QString& group); // one condition, as the server keeps a rule

signals:
    void changed();
    void asked();
    void finished();
    void fixReplaced(); // showFix has another script now

private:
    using ScriptText = code_edit::ScriptText;

    static QString opName(fleet::RuleOp op);
    static int languages();
    static QString valueText(const QJsonValue& v);

    std::optional<fleet::ResolvedField> field() const;
    void fill(const QJsonObject& rule);
    void loadFix(const QJsonObject& fix);
    static int packageFix(fleet::Packages::Op op); // its place among the fixes, 0 for none
    void offerFacts();
    void offerValues();
    void offerPackages();
    void judgeText();
    QString toText(); // why not, or ""
    QString toFields();
    bool taken(const QString& id) const;
    QString condition(QJsonObject probe) const; // what the parser says about one part
    QJsonObject fields() const;
    QString fieldsProblem() const; // what is missing or wrong first
    QJsonObject fixObject() const; // empty: none
    std::optional<fleet::Packages::Op> fixOp() const;
    Save m_save;
    QJsonArray m_rules;
    QJsonArray m_machines;
    // m_asText: the rule the text says, when it is one
    QJsonObject m_asText;
    QJsonObject m_keptFix;
    QString m_locked;
    QString m_title;
    QString m_id;
    QString m_fact;
    QString m_value;
    QString m_group;
    QString m_text;
    QString m_textProblem;
    QString m_refused;
    QString m_keptWhy;
    QStringList m_facts;
    QStringList m_values;
    QStringList m_groups;
    QList<fleet::RuleOp> m_ops;
    fleet::RuleOp m_op = fleet::RuleOp::Eq;
    QByteArray m_script;
    ScriptText::Eol m_eol = ScriptText::Eol::Lf;
    PickModel m_packages;
    // m_written: fields or text, which counts
    int m_page = Fields;
    int m_written = Fields;
    int m_fix = 0;
    bool m_shown = false;
    QString m_advice;
    // the first two: typed by the person
    bool m_ownId = false;
    bool m_titled = false;
    bool m_loading = false;
};

} // namespace updraft::fleet_ui
