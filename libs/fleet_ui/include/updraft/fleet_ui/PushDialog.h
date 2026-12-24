#pragma once
#include "updraft/ui_style/InfoBubble.h"
#include "updraft/fleet_ui/Choices.h"
#include "updraft/fleet_ui/MachinePicker.h"
#include "updraft/fleet/CommandKeys.h"
#include "updraft/fleet_ui/PrivateScripts.h"
#include "updraft/fleet_ui/PushPlanner.h"

#include <QCheckBox>
#include <QComboBox>
#include <QJsonArray>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QDateEdit>
#include <QRadioButton>
#include <QSpinBox>
#include <QWizard>

#include <thread>

namespace updraft::fleet_ui {

// What -> Who (with a live count of who would receive it) -> Review and sign. The dialog only gathers and checks; the
// caller sends the command (PushController) when the wizard is accepted.
class UPDRAFT_FLEET_UI_EXPORT PushDialog : public QWizard {
    Q_OBJECT
public:
    PushDialog(const QJsonArray &machines, qint64 lastSerial, QWidget *parent = nullptr);
    ~PushDialog() override;
    void preset(fleet::CommandAction action, const QString &product, const QString &version = {});

    void presetPackages(const fleet::Packages &p);
    void presetMachines(const QStringList &ids);   // chosen machines, ticked: who gets it is not asked again
    int nextId() const override;
    void presetTarget(const PushTarget &t);        // whoever an earlier push was for
    void setKeys(const fleet::CommandKeys &keys);   // the operators' keys file: which actions need two signatures
    void setPrivate(PrivateScripts *scripts) { m_encrypt->setPrivate(scripts); }
    EncryptChoice *encrypt() const { return m_encrypt; }
    bool encrypted() const { return action() == fleet::CommandAction::RunScript && m_encrypt->on(); }
    static QString profilesSummary(const fleet::Netboot &n);

    std::optional<fleet::Command> command() const { return m_command; }
    keys::KeyRef key() const { return m_keyField->key(); }
    packager_ui::KeyField *keyField() const { return m_keyField; }

    QComboBox *actionBox() const { return m_action; }
    QComboBox *productBox() const { return m_product; }
    QLineEdit *versionEdit() const { return m_version; }
    QRadioButton *everyoneRadio() const { return m_everyone; }
    QRadioButton *groupsRadio() const { return m_groupsRadio; }
    QListWidget *groupList() const { return m_groups; }
    MachinePicker *machinePicker() const { return m_machineList; }
    QLabel *chosenFor() const { return m_for; }
    QPushButton *otherMachines() const { return m_others; }
    QLabel *preview() const { return m_preview; }
    QLabel *review() const { return m_review; }
    QLineEdit *keyEdit() const { return m_key; }
    QCheckBox *overrideBox() const { return m_override; }
    QLineEdit *licenseEdit() const { return m_license; }
    QCheckBox *cosignBox() const { return m_cosign; }
    QLabel *cosignNote() const { return m_cosignNote; }
    QLineEdit *scriptFileEdit() const { return m_scriptFile; }
    QComboBox *interpreterBox() const { return m_interpreter; }
    QLineEdit *scriptArgsEdit() const { return m_scriptArgs; }
    QSpinBox *timeoutBox() const { return m_timeout; }
    ChecksEdit *checksEdit() const { return m_checks; }
    QLineEdit *fetchUrlEdit() const { return m_fetchUrl; }
    QLineEdit *fetchNameEdit() const { return m_fetchName; }
    QLineEdit *fetchShaEdit() const { return m_fetchSha; }
    QLineEdit *fetchSizeEdit() const { return m_fetchSize; }
    QLabel *fetchNote() const { return m_fetchNote; }
    QLineEdit *profilesFileEdit() const { return m_profilesFile; }
    QLabel *profilesNote() const { return m_profilesNote; }
    QComboBox *packagesOpBox() const { return m_packagesOp; }
    std::optional<fleet::Packages> packages(QString *why) const;  // the op, names and day chosen, checked
    QDateEdit *untilEdit() const { return m_until; }
    PickList *packagesEdit() const { return m_packageNames; }
    QLineEdit *vmsFileEdit() const { return m_vmsFile; }
    PickList *collectEdit() const { return m_collectNames; }
    PickList *collectVmsEdit() const { return m_collectVms; }
    QComboBox *validFor() const { return m_validFor; }
    QCheckBox *confirmBox() const { return m_confirm; }   // shown for a VM list that reverts or deletes a snapshot
    QLabel *problem() const { return m_problem; }
    QCheckBox *showResultsBox() const { return m_showResults; }
    void hashLocalCopy(const QString &path);   // fills SHA-256 and size from a local copy, off the GUI thread

private:
    PushTarget target() const;
    fleet::CommandAction action() const;
    void refresh();
    bool finish();
    bool finishCosign();    // makes the finished command one for two signatures, when that is ticked
    void refreshCosign();
    std::optional<fleet::Script> script(QString *why) const;
    QWidget *scriptForm();
    QWidget *fetchForm();
    std::optional<fleet::Fetch> fetch() const;
    QString fetchName() const;   // the name field, or the URL's last part
    QWidget *netbootForm();
    std::optional<fleet::Netboot> profiles(QString *why) const;   // the chosen profiles file, read and checked
    QWidget *packagesForm();
    void packagesOpChanged();
    QWidget *collectForm();
    std::optional<fleet::Collect> collect(QString *why) const;    // the names typed in, sealed to the chosen key
    QStringList collectNames() const;
    QStringList collectVms() const;
    fleet::Collect collectChoice() const;   // without the key it is sealed to
    QWidget *vmsForm();
    std::optional<fleet::Vms> vms(QString *why) const;            // the chosen VM list, read and checked
    std::optional<BuiltCommand> buildSpecial() const;             // netboot, fetch, packages, vm: from their own fields; nullopt for the rest
    QStringList warnings() const;   // what the chosen VM list would lose for good
    QString describeSpecial(fleet::CommandAction a);
    static QString takenBy(fleet::CommandAction a);

    QJsonArray m_machines;
    qint64 m_lastSerial;
    QComboBox *m_action, *m_product, *m_validFor;
    QComboBox *m_versionBox, *m_licenseBox;
    QLineEdit *m_version, *m_key;
    packager_ui::KeyField *m_keyField = nullptr;
    QRadioButton *m_everyone, *m_groupsRadio, *m_pick;
    QListWidget *m_groups;
    MachinePicker *m_machineList;
    bool m_whoKnown = false;      // the machines were chosen before this was opened
    QLabel *m_for;                // "For: Lobby, Lab host", in place of the page that asks
    QPushButton *m_others;
    QWidget *m_knownRow = nullptr;
    QLabel *m_preview, *m_review, *m_problem, *m_productLabel, *m_versionLabel;
    QCheckBox *m_override;
    QLineEdit *m_license;
    QLabel *m_licenseLabel = nullptr;
    QCheckBox *m_cosign;
    QLabel *m_cosignNote;
    EncryptChoice *m_encrypt = new EncryptChoice;
    fleet::CommandKeys m_keys;
    QWizardPage *m_whoPage = nullptr;
    QWidget *m_scriptBox = nullptr;
    QLineEdit *m_scriptFile = nullptr, *m_scriptArgs = nullptr;
    QComboBox *m_interpreter = nullptr;
    QSpinBox *m_timeout = nullptr;
    ChecksEdit *m_checks = nullptr;
    QWidget *m_fetchBox = nullptr;
    QLineEdit *m_fetchUrl = nullptr, *m_fetchName = nullptr, *m_fetchSha = nullptr, *m_fetchSize = nullptr;
    QLabel *m_fetchNote = nullptr;
    QWidget *m_netbootBox = nullptr;
    QLineEdit *m_profilesFile = nullptr;
    QLabel *m_profilesNote = nullptr;
    QWidget *m_packagesBox = nullptr;
    QComboBox *m_packagesOp = nullptr;
    ui_style::InfoBubble *m_packagesInfo = nullptr, *m_licenseInfo = nullptr;
    PickList *m_packageNames = nullptr;
    QDateEdit *m_until = nullptr;
    QLabel *m_untilLabel = nullptr, *m_namesLabel = nullptr;
    QWidget *m_collectBox = nullptr;
    PickList *m_collectVms = nullptr, *m_collectNames = nullptr;
    QWidget *m_vmsBox = nullptr;
    QLineEdit *m_vmsFile = nullptr;
    QLabel *m_vmsNote = nullptr;
    QCheckBox *m_confirm = nullptr;
    QCheckBox *m_showResults = new QCheckBox(QStringLiteral("Show the combined results after sending"));
    std::thread m_hasher;   // hashing a local copy; joined before the next one and in the destructor
    std::optional<fleet::Command> m_command;
    ui_style::InfoBubble *m_reviewInfo = nullptr;
};

} // namespace updraft::fleet_ui
