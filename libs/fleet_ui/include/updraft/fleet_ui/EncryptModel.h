#pragma once
#include "updraft/fleet_ui/PrivateScripts.h"

#include <QtQml/qqmlregistration.h>

namespace updraft::fleet_ui {

// EncryptChoice for a Qt Quick window, by the same rules: on when it can be; when it could be before and now can't, it stays
// on and blocks until the person turns it off.
class UPDRAFT_FLEET_UI_EXPORT EncryptModel : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by RunReview")
    Q_PROPERTY(bool on READ on NOTIFY changed FINAL)
    Q_PROPERTY(bool offered READ offered NOTIFY changed FINAL)        // there is something to choose
    Q_PROPERTY(bool blocked READ blocked NOTIFY changed FINAL)
    Q_PROPERTY(QString note READ note NOTIFY changed FINAL)
    Q_PROPERTY(QString about READ about NOTIFY changed FINAL)
    Q_PROPERTY(bool mayAccept READ mayAccept NOTIFY changed FINAL)    // a changed key that can be accepted here
public:
    using QObject::QObject;
    void begin(PrivateScripts *scripts, const PushTarget &target);    // a new question: nothing declined yet

    bool on() const { return offered() && !m_declined; }
    bool offered() const { return m_offer.possible || m_offer.lost; }
    bool blocked() const { return on() && !m_offer.possible; }
    QString note() const;
    QString about() const;
    bool mayAccept() const { return blocked() && m_offer.acceptable; }

    Q_INVOKABLE void toggle();
    Q_INVOKABLE void accept();

signals:
    void changed();

private:
    void look();
    QPointer<PrivateScripts> m_scripts;
    PushTarget m_target;
    PrivateScripts::Offer m_offer;
    bool m_declined = false;
};

} // namespace updraft::fleet_ui
