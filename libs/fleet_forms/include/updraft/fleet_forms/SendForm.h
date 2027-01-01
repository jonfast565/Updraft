// +--------------------------------------------------------------------------------------------------+
// | File:        SendForm.h                                                                          |
// | Description: One kind of command while it is filled in: what is missing, what it will do, and    |
// |              the command itself.                                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet_forms/Export.h"
#include "updraft/fleet_forms/PushPlanner.h"

#include <QObject>
#include <QStringList>
#include <QtQml/qqmlregistration.h>

namespace updraft::fleet_ui
{

// One kind of command while it is filled in: what is missing, what it will do, and the command itself. SendDesk asks
// who it is for and approves it; a new kind of command is a new form, listed in SendDesk::forms.
class UPDRAFT_FLEET_FORMS_EXPORT SendForm : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by SendDesk")
    Q_PROPERTY(QString problem READ problem NOTIFY changed FINAL)
    Q_PROPERTY(bool wide READ wide CONSTANT FINAL) // a list beside its fields
public:
    // What files of this computer became on the fleet server's shelf.
    struct Parcel
    {
        std::string name;
        std::string key;
        std::uint64_t size = 0;
        std::vector<std::string> files; // what they are called there
    };

    struct Order
    {
        PushTarget target;
        QDateTime now;
        qint64 lastSerial = 0;
        int minutes = 24 * 60;
        std::optional<Parcel> parcel = {};
    };

    using QObject::QObject;

    virtual void setAction(fleet::CommandAction a)
    {
        m_action = a;
        emit changed();
    }

    fleet::CommandAction action() const { return m_action; }

    virtual void setMachines(const QJsonArray&) {} // to offer what they report

    virtual void setCommands(const QJsonArray&) {} // the same, from those sent before

    virtual void begin() {} // empty again

    virtual QString problem() const = 0;  // why it can't go on yet; "" when it can
    virtual QString sentence() const = 0; // "Install acme-app 2.1.0"

    virtual QString takenBy() const { return {}; } // which machines act on it, and what comes back

    virtual QStringList cautions() const { return {}; } // good to know before approving

    virtual QStringList losses() const { return {}; } // gone for good: asks to be acknowledged

    virtual QString refusal(const QJsonObject&) const { return {}; } // why this machine is known not to do it

    virtual int validMinutes() const { return 24 * 60; } // "Valid for", until somebody chooses

    virtual bool isPrivate() const { return false; } // encrypted for its machines: somebody has to vouch for each

    virtual QStringList leaves() const { return {}; } // files of this computer that have to be on the server first

    virtual bool wide() const { return false; }

    virtual BuiltCommand build(const Order& o) const = 0;

signals:
    void changed();

private:
    fleet::CommandAction m_action = fleet::CommandAction::CheckNow;
};

} // namespace updraft::fleet_ui
