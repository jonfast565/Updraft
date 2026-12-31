// +--------------------------------------------------------------------------------------------------+
// | File:        PlanForm.h                                                                          |
// | Description: Makes a staged rollout, or changes one that has not started: what goes out, and its |
// |              rings.                                                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet_forms/Export.h"
#include "updraft/fleet_forms/RowsModel.h"
#include "updraft/model/Policy.h"
#include "updraft/model/ProductPolicy.h"
#include "updraft/rollout/Inventory.h"
#include "updraft/rollout/Plan.h"

#include <QString>

#include <functional>
#include <optional>

namespace updraft::fleet_ui
{

// Makes a staged rollout, or changes one that has not started: what goes out, and its rings. Nothing is approved or
// sent here. Each field says what is wrong with it, by the rules the plan file is read with.
class UPDRAFT_FLEET_FORMS_EXPORT PlanForm : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by ConsoleDesk")
    Q_PROPERTY(QString title READ title NOTIFY changed FINAL)
    Q_PROPERTY(QString fixed READ fixed NOTIFY changed FINAL) // what goes out, when that can't be changed here
    Q_PROPERTY(QString name READ name WRITE setName NOTIFY changed FINAL)
    Q_PROPERTY(QString nameProblem READ nameProblem NOTIFY changed FINAL)
    Q_PROPERTY(QString usualName READ usualName NOTIFY changed FINAL) // without one of its own
    Q_PROPERTY(int what READ what WRITE setWhat NOTIFY changed FINAL)
    Q_PROPERTY(QString policy READ policy NOTIFY changed FINAL)
    Q_PROPERTY(QString policyProblem READ policyProblem NOTIFY changed FINAL)
    Q_PROPERTY(QStringList products READ products NOTIFY changed FINAL)
    Q_PROPERTY(QString product READ product WRITE setProduct NOTIFY changed FINAL)
    Q_PROPERTY(QStringList versions READ versions NOTIFY changed FINAL) // in the library and in the policy file
    Q_PROPERTY(QString version READ version WRITE setVersion NOTIFY changed FINAL)
    Q_PROPERTY(QString versionProblem READ versionProblem NOTIFY changed FINAL)
    Q_PROPERTY(QStringList channels READ channels NOTIFY changed FINAL)
    Q_PROPERTY(QString channel READ channel WRITE setChannel NOTIFY changed FINAL)
    Q_PROPERTY(QString script READ script NOTIFY changed FINAL)
    Q_PROPERTY(QString scriptProblem READ scriptProblem NOTIFY changed FINAL)
    Q_PROPERTY(QStringList languages READ languages CONSTANT FINAL)
    Q_PROPERTY(int language READ language WRITE setLanguage NOTIFY changed FINAL)
    Q_PROPERTY(QString arguments READ arguments WRITE setArguments NOTIFY changed FINAL)
    Q_PROPERTY(QString argumentsProblem READ argumentsProblem NOTIFY changed FINAL)
    Q_PROPERTY(updraft::quick_style::RowsModel* rings READ rings CONSTANT
                   FINAL) // who, percent, groups, soak, failures, results, problem, adds
    Q_PROPERTY(QStringList groups READ groups NOTIFY changed FINAL) // host groups to choose from
    Q_PROPERTY(bool mayAdd READ mayAdd NOTIFY changed FINAL)
    Q_PROPERTY(QStringList cautions READ cautions NOTIFY changed FINAL)
    Q_PROPERTY(QString whyNot READ whyNot NOTIFY changed FINAL)
public:
    enum What
    {
        Version,
        Script
    };
    Q_ENUM(What)

    enum Who
    {
        Everyone,
        Percent,
        Groups
    };
    Q_ENUM(Who)

    enum File
    {
        PolicyFile,
        ScriptFile
    };

    using Save = std::function<void(const rollout::Plan&)>;
    using Pick = std::function<QString(File)>; // asks for a file; "" = cancelled
    explicit PlanForm(QObject* parent = nullptr);

    void setPick(Pick pick) { m_pick = std::move(pick); }

    using Library = std::function<QStringList(const QString& product)>; // the versions the server has

    void setLibrary(Library library) { m_library = std::move(library); }

    void ask(const rollout::Inventory& inv, const rollout::Plan& draft, Save save);
    rollout::Plan plan() const; // as it is now, right or wrong

    QString title() const { return m_plan.revision > 0 ? tr("Edit rollout") : tr("New staged rollout"); }

    QString fixed() const;

    QString name() const { return m_name; }

    void setName(const QString& n);
    QString nameProblem() const;
    QString usualName() const;

    int what() const { return m_what; }

    void setWhat(int w);

    QString policy() const { return m_policyFile; }

    QString policyProblem() const
    {
        return m_policyFile.isEmpty() || m_policy ? QString() : tr("Can't be read as a policy.");
    }

    QStringList products() const;

    QString product() const { return m_product; }

    void setProduct(const QString& p);
    QStringList versions() const;

    QString version() const { return m_version; }

    void setVersion(const QString& v);
    QString versionProblem() const;
    QStringList channels() const;

    QString channel() const { return m_channel; }

    void setChannel(const QString& c);

    QString script() const { return m_scriptFile; }

    QString scriptProblem() const;
    QStringList languages() const;
    int language() const;
    void setLanguage(int i);

    QString arguments() const { return m_arguments; }

    void setArguments(const QString& a);
    QString argumentsProblem() const;

    RowsModel* rings() { return &m_rows; }

    QStringList groups() const { return m_groups; }

    bool mayAdd() const { return m_rings.size() < std::size_t(rollout::Plan::kMaxRings); }

    QStringList cautions() const;
    QString whyNot() const;

    Q_INVOKABLE void choosePolicy();
    Q_INVOKABLE void chooseScript();
    Q_INVOKABLE void usePolicy(const QString& file);
    Q_INVOKABLE void useScript(const QString& file);
    Q_INVOKABLE void addRing(); // the next one; before "everyone", which has to stay last
    Q_INVOKABLE void removeRing(const QString& ring);
    Q_INVOKABLE void setWho(const QString& ring, int who);
    Q_INVOKABLE void setPercent(const QString& ring, const QString& percent);
    Q_INVOKABLE void toggleGroup(const QString& ring, const QString& group);
    Q_INVOKABLE void setNumber(const QString& ring, const QString& what, int value); // soak, failures, results
    Q_INVOKABLE QVariantList choices(const QString& what, int now) const; // [{value, text}], with what it is now
    Q_INVOKABLE void save();

    Q_INVOKABLE void close() { m_save = {}; }

signals:
    void changed();
    void asked();
    void finished();

private:
    struct Row
    {
        QString key;
        Who who = Percent;
        rollout::Ring ring;
    };

    static QString q(const std::string& s);

    Row* row(const QString& key);
    void take(const rollout::Ring& r, std::size_t at);
    void edited();
    const ProductPolicy* known() const;
    rollout::Inventory m_inventory;
    rollout::Plan m_plan;
    Save m_save;
    Pick m_pick;
    Library m_library;
    QString m_name;
    QString m_policyFile;
    QString m_product;
    QString m_version;
    QString m_channel;
    QString m_scriptFile;
    QString m_language;
    QString m_arguments;
    std::optional<Policy> m_policy;
    std::optional<std::string> m_body;
    // m_made: rows ever made, for their keys
    int m_what = Version;
    int m_made = 0;
    std::vector<Row> m_rings;
    QStringList m_groups;
    RowsModel m_rows;
};

} // namespace updraft::fleet_ui
