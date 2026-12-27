// +--------------------------------------------------------------------------------------------------+
// | File:        ProductView.h                                                                       |
// | Description: What the window says about one product, and what may be done with it, from the      |
// |              agent's facts (listProducts).                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/ui/Export.h"
#include "updraft/ui_style/Theme.h"

#include <QJsonObject>
#include <QString>

namespace updraft::ui
{

// What the window says about one product, and what may be done with it, from the agent's facts (listProducts).
class UPDRAFT_UI_EXPORT ProductView
{
public:
    struct Status
    {
        QString text;
        ui_style::Tone tone = ui_style::Tone::Neutral;
    };

    ProductView() = default;

    explicit ProductView(QJsonObject product)
        : m_o(std::move(product))
    {}

    bool empty() const { return m_o.isEmpty(); }

    QString name() const { return text(u"name"); }

    QString installed() const { return text(u"installed"); }

    QString previous() const { return text(u"previous"); }

    QString target() const { return text(u"target"); }

    QString channel() const { return text(u"channel"); }

    QJsonObject pending() const { return m_o.value(u"pending").toObject(); }

    bool repairable() const { return m_o.value(u"repairable").toBool(); }

    QString changeDir() const { return text(u"changeDir"); } // where its own setup can change it, "" when it has none

    QString available() const; // the version on offer, "" when it is the installed one or there is none
    // A downloaded release the person can decide about; not one that was only fetched ahead of its time.
    bool asks() const;
    Status status() const;        // while nothing of it is being installed
    QString detail() const;       // a sentence more than the status, "" when there is none
    QString updateHeld() const;   // why it cannot be updated by hand, "" when it can
    QString rollBackHeld() const; // why it cannot be rolled back, "" when it can

    static QString openApplication(const QJsonObject& pending); // the name of the one an update waits for

private:
    QString text(QStringView key) const { return m_o.value(key).toString(); }

    QString action() const { return text(u"action"); }

    bool skipped() const { return !target().isEmpty() && text(u"skipped") == target() && action() == u"upgrade"; }

    bool waitsForPerson() const
    {
        return m_o.value(u"needsPerson").toBool() && action() == u"blocked";
    } // going back needs a signature

    bool staged() const { return target().isEmpty() && text(u"reason").startsWith(u"outside staged rollout"); }

    Status pendingStatus() const;
    QJsonObject m_o;
};

} // namespace updraft::ui
