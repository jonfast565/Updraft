// +--------------------------------------------------------------------------------------------------+
// | File:        FetchForm.h                                                                         |
// | Description: A file for the machines' downloads folders: where it is, and the hash and size that |
// |              are its identity.                                                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet_forms/Export.h"
#include "updraft/fleet_forms/LocalCopy.h"
#include "updraft/fleet_forms/SendForm.h"

namespace updraft::fleet_ui
{

// A file for the machines' downloads folders: where it is, and the hash and size that are its identity.
class UPDRAFT_FLEET_FORMS_EXPORT FetchForm : public SendForm
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by SendDesk")
    Q_PROPERTY(QString address READ address WRITE setAddress NOTIFY changed FINAL)
    Q_PROPERTY(QString name READ name WRITE setName NOTIFY changed FINAL)
    Q_PROPERTY(QString given READ given NOTIFY changed FINAL) // the name it gets when none is typed
    Q_PROPERTY(QString sha READ sha WRITE setSha NOTIFY changed FINAL)
    Q_PROPERTY(QString size READ size WRITE setSize NOTIFY changed FINAL)
    Q_PROPERTY(QString addressProblem READ addressProblem NOTIFY changed FINAL)
    Q_PROPERTY(QString nameProblem READ nameProblem NOTIFY changed FINAL)
    Q_PROPERTY(QString shaProblem READ shaProblem NOTIFY changed FINAL)
    Q_PROPERTY(QString sizeProblem READ sizeProblem NOTIFY changed FINAL)
    Q_PROPERTY(bool reading READ reading NOTIFY changed FINAL) // a local copy
    Q_PROPERTY(double progress READ progress NOTIFY progressChanged FINAL)
    Q_PROPERTY(QString note READ note NOTIFY changed FINAL)
public:
    explicit FetchForm(QObject* parent = nullptr);

    void setPick(std::function<QString()> pick) { m_copy.setPick(std::move(pick)); }

    void begin() override;
    QString problem() const override;
    QString sentence() const override;
    QString takenBy() const override;
    BuiltCommand build(const Order& o) const override;

    QString address() const { return m_address; }

    void setAddress(const QString& a) { set(&m_address, a.trimmed()); }

    QString name() const { return m_name; }

    void setName(const QString& n) { set(&m_name, n.trimmed()); }

    QString given() const;

    QString sha() const { return m_sha; }

    void setSha(const QString& s) { set(&m_sha, s.trimmed().toLower()); }

    QString size() const { return m_size; }

    void setSize(const QString& s) { set(&m_size, s.trimmed()); }

    QString addressProblem() const;
    QString nameProblem() const;
    QString shaProblem() const;
    QString sizeProblem() const;

    bool reading() const { return m_copy.reading(); }

    double progress() const { return m_copy.progress(); }

    QString note() const { return m_note; }

    Q_INVOKABLE void chooseCopy();
    Q_INVOKABLE void readCopy(const QString& path); // fills in the hash and the size

    Q_INVOKABLE void stopReading() { m_copy.stop(); }

signals:
    void progressChanged();

private:
    void took(const LocalCopy::Identity& i);
    void set(QString* field, const QString& value);
    fleet::Fetch fetch() const;
    QString m_address;
    QString m_name;
    QString m_sha;
    QString m_size;
    QString m_note;
    LocalCopy m_copy;
};

} // namespace updraft::fleet_ui
