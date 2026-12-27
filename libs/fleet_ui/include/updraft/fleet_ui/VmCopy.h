// +--------------------------------------------------------------------------------------------------+
// | File:        VmCopy.h                                                                            |
// | Description: What is asked before a VM is copied: a name, how many, the network, and whether     |
// |              they start.                                                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet/Vms.h"
#include "updraft/fleet_ui/Export.h"

#include <QJsonObject>
#include <QObject>
#include <QStringList>
#include <QtQml/qqmlregistration.h>

namespace updraft::fleet_ui
{

// What is asked before a VM is copied: a name, how many, the network, and whether they start. The rest follows from the
// original.
class UPDRAFT_FLEET_UI_EXPORT VmCopy : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by MachineVms")
    Q_PROPERTY(QString original READ original NOTIFY changed FINAL)
    Q_PROPERTY(QString name READ name WRITE setName NOTIFY changed FINAL) // of the first; the others count on
    Q_PROPERTY(int count READ count WRITE setCount NOTIFY changed FINAL)
    Q_PROPERTY(QString network READ network WRITE setNetwork NOTIFY changed FINAL)
    Q_PROPERTY(QStringList networks READ networks NOTIFY changed FINAL)
    Q_PROPERTY(bool start READ start WRITE setStart NOTIFY changed FINAL)
    Q_PROPERTY(QString nameProblem READ nameProblem NOTIFY changed FINAL)
    Q_PROPERTY(QString made READ made NOTIFY changed FINAL) // "Makes lab02, lab03."; "" for one
    Q_PROPERTY(bool ready READ ready NOTIFY changed FINAL)
public:
    static constexpr int kMost = 8;

    explicit VmCopy(QObject* parent = nullptr)
        : QObject(parent)
    {}

    static QString whyNot(const QJsonObject& facts, const QString& original); // "" = this one can be copied from here
    void begin(const QJsonObject& facts, const QString& original);

    QString original() const { return m_original; }

    QString name() const { return m_name; }

    int count() const { return m_count; }

    QString network() const { return m_network; }

    QStringList networks() const { return m_networks; }

    bool start() const { return m_start; }

    void setName(const QString& name);
    void setCount(int count);
    void setNetwork(const QString& network);
    void setStart(bool start);
    QStringList names() const;
    QString nameProblem() const;
    QString made() const;

    bool ready() const { return nameProblem().isEmpty() && m_networks.contains(m_network); }

    fleet::Vms vms() const; // a MAC of its own for each

signals:
    void changed();

private:
    QString m_original;
    QString m_hypervisor;
    QString m_name;
    QString m_network;
    QStringList m_networks;
    QStringList m_taken;
    int m_count = 1;
    bool m_start = true;
};

} // namespace updraft::fleet_ui
