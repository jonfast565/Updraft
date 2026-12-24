#pragma once
#include "updraft/fleet_ui/PickModel.h"
#include "updraft/fleet_ui/SendForm.h"
#include "updraft/ui_style/BackgroundJob.h"

namespace updraft::fleet_ui {

// Install, roll back, check, pause, resume and restart: a product and a version at most.
class UPDRAFT_FLEET_UI_EXPORT ActionForm : public SendForm {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by SendDesk")
    Q_PROPERTY(bool takesProduct READ takesProduct NOTIFY changed FINAL)
    Q_PROPERTY(bool takesVersion READ takesVersion NOTIFY changed FINAL)
    Q_PROPERTY(QStringList products READ products NOTIFY changed FINAL)
    Q_PROPERTY(QString product READ product WRITE setProduct NOTIFY changed FINAL)
    Q_PROPERTY(QStringList versions READ versions NOTIFY changed FINAL)              // installed or waiting somewhere, newest first
    Q_PROPERTY(QString version READ version WRITE setVersion NOTIFY changed FINAL)
    Q_PROPERTY(QString versionProblem READ versionProblem NOTIFY changed FINAL)      // once something is typed
    Q_PROPERTY(bool anyTime READ anyTime WRITE setAnyTime NOTIFY changed FINAL)      // outside the maintenance window too
    Q_PROPERTY(QString license READ license WRITE setLicense NOTIFY changed FINAL)
public:
    using SendForm::SendForm;
    void setMachines(const QJsonArray &machines) override;
    void begin() override;
    QString problem() const override;
    QString sentence() const override;
    QString takenBy() const override;
    QStringList cautions() const override;
    QStringList losses() const override;
    QString refusal(const QJsonObject &machine) const override;
    BuiltCommand build(const Order &o) const override;

    bool takesProduct() const { return PushPlanner::needsProduct(action()); }
    bool takesVersion() const { return action() == fleet::CommandAction::Install; }
    QStringList products() const;
    QString product() const { return m_product; }
    void setProduct(const QString &p);
    QStringList versions() const { return PushPlanner::versions(m_machines, m_product); }
    QString version() const { return m_version; }
    void setVersion(const QString &v);
    QString versionProblem() const;
    bool anyTime() const { return m_anyTime; }
    void setAnyTime(bool on);
    QString license() const { return m_license; }
    void setLicense(const QString &l);

private:
    QJsonArray m_machines;
    QString m_product, m_version, m_license;
    bool m_anyTime = false;
};

// The machines' own packages and the operating system's updates.
class UPDRAFT_FLEET_UI_EXPORT PackagesForm : public SendForm {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by SendDesk")
    Q_PROPERTY(QStringList ops READ ops CONSTANT FINAL)
    Q_PROPERTY(int op READ op WRITE setOp NOTIFY changed FINAL)                      // into ops
    Q_PROPERTY(QString about READ about NOTIFY changed FINAL)
    Q_PROPERTY(bool takesNames READ takesNames NOTIFY changed FINAL)
    Q_PROPERTY(bool takesKbs READ takesKbs NOTIFY changed FINAL)
    Q_PROPERTY(bool takesDay READ takesDay NOTIFY changed FINAL)
    Q_PROPERTY(QString day READ day WRITE setDay NOTIFY changed FINAL)
    Q_PROPERTY(QString dayProblem READ dayProblem NOTIFY changed FINAL)
    Q_PROPERTY(updraft::fleet_ui::PickModel *names READ names CONSTANT FINAL)
public:
    explicit PackagesForm(QObject *parent = nullptr);
    void setMachines(const QJsonArray &machines) override;
    void begin() override;
    void use(const fleet::Packages &p);
    QString problem() const override;
    QString sentence() const override;
    QString takenBy() const override;
    QStringList cautions() const override;
    QStringList losses() const override;
    QString refusal(const QJsonObject &machine) const override;
    BuiltCommand build(const Order &o) const override;

    QStringList ops() const;
    int op() const { return m_op; }
    void setOp(int op);
    QString about() const;
    bool takesNames() const { return fleet::Packages::takesNames(chosen()); }
    bool takesKbs() const { return fleet::Packages::takesKbs(chosen()); }
    bool takesDay() const { return chosen() == fleet::Packages::Op::HoldUpdates; }
    QString day() const { return m_day; }
    void setDay(const QString &d);
    QString dayProblem() const;
    PickModel *names() { return &m_names; }

private:
    struct Choice { fleet::Packages::Op op; const char *text, *about; };
    static const QList<Choice> &choices();
    fleet::Packages::Op chosen() const { return choices()[m_op].op; }
    fleet::Packages packages() const;
    QString nameProblem(const QString &typed) const;
    QJsonArray m_machines;
    PickModel m_names;
    QString m_day;
    int m_op = 0;
};

// A file for the machines' downloads folders: where it is, and the hash and size that are its identity.
class UPDRAFT_FLEET_UI_EXPORT FetchForm : public SendForm {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by SendDesk")
    Q_PROPERTY(QString address READ address WRITE setAddress NOTIFY changed FINAL)
    Q_PROPERTY(QString name READ name WRITE setName NOTIFY changed FINAL)
    Q_PROPERTY(QString given READ given NOTIFY changed FINAL)                        // the name it gets when none is typed
    Q_PROPERTY(QString sha READ sha WRITE setSha NOTIFY changed FINAL)
    Q_PROPERTY(QString size READ size WRITE setSize NOTIFY changed FINAL)
    Q_PROPERTY(QString addressProblem READ addressProblem NOTIFY changed FINAL)
    Q_PROPERTY(QString nameProblem READ nameProblem NOTIFY changed FINAL)
    Q_PROPERTY(QString shaProblem READ shaProblem NOTIFY changed FINAL)
    Q_PROPERTY(QString sizeProblem READ sizeProblem NOTIFY changed FINAL)
    Q_PROPERTY(bool reading READ reading NOTIFY changed FINAL)                       // a local copy
    Q_PROPERTY(double progress READ progress NOTIFY progressChanged FINAL)
    Q_PROPERTY(QString note READ note NOTIFY changed FINAL)
public:
    explicit FetchForm(QObject *parent = nullptr);
    void setPick(std::function<QString()> pick) { m_pick = std::move(pick); }
    void begin() override;
    QString problem() const override;
    QString sentence() const override;
    QString takenBy() const override;
    BuiltCommand build(const Order &o) const override;

    QString address() const { return m_address; }
    void setAddress(const QString &a) { set(&m_address, a.trimmed()); }
    QString name() const { return m_name; }
    void setName(const QString &n) { set(&m_name, n.trimmed()); }
    QString given() const;
    QString sha() const { return m_sha; }
    void setSha(const QString &s) { set(&m_sha, s.trimmed().toLower()); }
    QString size() const { return m_size; }
    void setSize(const QString &s) { set(&m_size, s.trimmed()); }
    QString addressProblem() const;
    QString nameProblem() const;
    QString shaProblem() const;
    QString sizeProblem() const;
    bool reading() const { return m_job.running(); }
    double progress() const { return m_progress; }
    QString note() const { return m_note; }

    Q_INVOKABLE void chooseCopy();
    Q_INVOKABLE void readCopy(const QString &path);                                  // fills in the hash and the size
    Q_INVOKABLE void stopReading() { m_job.cancel(); }

signals:
    void progressChanged();

private:
    struct Identity { std::string sha; qint64 size = 0; bool ok = false; };
    Identity hash(const std::string &path, qint64 total);                            // on the job's thread
    void took(const Identity &i);
    void set(QString *field, const QString &value);
    fleet::Fetch fetch() const;
    std::function<QString()> m_pick;
    QString m_address, m_name, m_sha, m_size, m_note;
    double m_progress = 0;
    ui_style::BackgroundJob m_job;                                                   // last: its thread uses the rest
};

// Files the machines' owners listed, and pictures of VMs.
class UPDRAFT_FLEET_UI_EXPORT CollectForm : public SendForm {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by SendDesk")
    Q_PROPERTY(updraft::fleet_ui::PickModel *lists READ lists CONSTANT FINAL)
    Q_PROPERTY(updraft::fleet_ui::PickModel *vms READ vms CONSTANT FINAL)
public:
    explicit CollectForm(QObject *parent = nullptr);
    void setMachines(const QJsonArray &machines) override;
    void begin() override;
    QString problem() const override;
    QString sentence() const override;
    QString takenBy() const override;
    QString refusal(const QJsonObject &machine) const override;
    BuiltCommand build(const Order &o) const override;
    PickModel *lists() { return &m_lists; }
    PickModel *vms() { return &m_vms; }

private:
    fleet::Collect collect() const;
    PickModel m_lists, m_vms;
};

} // namespace updraft::fleet_ui
