// +--------------------------------------------------------------------------------------------------+
// | File:        BootProfilesForm.h                                                                  |
// | Description: The machines a boot server installs over the network: which one, with what, and the |
// |              installer's answer file.                                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet/ProfilesFile.h"
#include "updraft/fleet_forms/Export.h"
#include "updraft/fleet_forms/LocalCopy.h"
#include "updraft/fleet_forms/RecordForm.h"
#include "updraft/fleet_forms/Records.h"

namespace updraft::fleet_ui
{

// The machines a boot server installs over the network: which one, with what, and the installer's answer file. To clear
// what the server has is a choice of its own, never an empty list.
class UPDRAFT_FLEET_FORMS_EXPORT BootProfilesForm : public RecordForm
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by SendDesk")
    Q_PROPERTY(bool clearing READ clearing WRITE setClearing NOTIFY changed FINAL)
    Q_PROPERTY(updraft::quick_style::RowsModel* files READ files CONSTANT
                   FINAL) // label, needed, driver, name, sha, nameProblem, shaProblem, known
    Q_PROPERTY(bool takesDrivers READ takesDrivers NOTIFY changed FINAL)
    Q_PROPERTY(QVariantList placeholders READ placeholders NOTIFY changed FINAL) // [{word, about}]
    Q_PROPERTY(QStringList unknownWords READ unknownWords NOTIFY changed
                   FINAL) // placeholders in the answer file that nothing fills in
    Q_PROPERTY(QString answerNote READ answerNote NOTIFY changed FINAL)
    Q_PROPERTY(QString whyNoExample READ whyNoExample NOTIFY changed FINAL)
    Q_PROPERTY(QString reading READ reading NOTIFY changed FINAL) // the file whose local copy is read; "" for none
    Q_PROPERTY(double progress READ progress NOTIFY progressChanged FINAL)
public:
    explicit BootProfilesForm(QObject* parent = nullptr);

    void setCopyPick(Pick pick) { m_copy.setPick(std::move(pick)); }

    void setCommands(const QJsonArray& commands) override;
    void begin() override;

    QString problem() const override
    {
        return m_clearing ? QString() : !reading().isEmpty() ? tr("Reading the local copy.") : RecordForm::problem();
    }

    QString sentence() const override;
    QString takenBy() const override;
    QStringList cautions() const override;
    QStringList losses() const override;
    BuiltCommand build(const Order& o) const override;

    bool clearing() const { return m_clearing; }

    void setClearing(bool on);

    RowsModel* files() { return &m_files; }

    bool takesDrivers() const;
    QVariantList placeholders() const;
    QStringList unknownWords() const;
    QString answerNote() const;
    QString whyNoExample() const;

    QString reading() const { return m_copy.reading() ? m_readingFor : QString(); }

    double progress() const { return m_copy.progress(); }

    QString record() const override { return m_all.count() == 0 ? QString() : QString::number(m_all.chosen()); }

    QVariantMap values() const override;
    QVariantMap labels() const override;
    QVariantMap choices() const override;

    QVariantMap offers() const override { return {}; }

    QString listName() const override { return tr("Machines to install"); }

    QString whyNotAdd() const override;

    Q_INVOKABLE void example(); // fills in what is empty, for this system
    Q_INVOKABLE void take(const QString& file,
                          const QString& name); // a known name, with its hash if another machine here has it
    Q_INVOKABLE void addDriver();
    Q_INVOKABLE void removeDriver(const QString& file);
    Q_INVOKABLE void chooseCopy(const QString& file);
    Q_INVOKABLE void readCopy(const QString& file, const QString& path);

    Q_INVOKABLE void stopReading() { m_copy.stop(); }

    static QString systemName(fleet::BootProfile::Kind k);

signals:
    void progressChanged();

protected:
    QList<Row> list() const override;

    fleet::FieldProblems check(int index) const override
    {
        return fleet::Netboot::check(netboot(), std::size_t(index));
    }

    QString valueOf(int index, const QString& field) const override;
    void put(const QString& field, const QVariant& value) override;

    void pick(int id) override { m_all.choose(id); }

    void addNew() override;
    void addCopy() override;
    void drop() override;

    void takeBack() override { m_all.restore(); }

    QString read(const QString& path) override;

    std::string text() const override { return fleet::ProfilesFile::text(netboot()); }

    int count() const override { return m_all.count(); }

    QString problemText(const QString& field, const QString& value, const QString& text) const override;

private:
    using Profile = fleet::BootProfile;

    static QString q(const std::string& s);

    static fleet::FileRef* fileOf(Profile& profile, const QString& key); // "kernel", "drivers.2"
    static fleet::FileRef* fileOfKind(Profile& profile, Profile::Kind kind, const QString& key);
    static void clearPlaceholders(Profile* profile);
    QString knownHash(const QString& name) const; // that a machine here has for this file; "" for none
    static const QStringList& examples();         // every example's answer file
    fleet::Netboot netboot() const;
    void putFiles();
    QStringList knownFor(const QString& file, Profile::Kind kind) const;
    QString fileLabel(const QString& file) const;
    Records<Profile> m_all;
    RowsModel m_files;
    QStringList m_known; // names of files fetched before
    QString m_readingFor;
    bool m_clearing = false;
    LocalCopy m_copy;
};

} // namespace updraft::fleet_ui
