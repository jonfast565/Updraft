// +--------------------------------------------------------------------------------------------------+
// | File:        LicensePage.h                                                                       |
// | Description: The setup wizard's page that shows the licence and holds the person there until     |
// |              they accept it.                                                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/setup_ui/SetupPage.h"
#include "updraft/setup_ui/SetupWords.h"

namespace updraft::setup_ui
{

class UPDRAFT_SETUP_UI_EXPORT LicensePage : public SetupPage
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by SetupWizard")
    Q_PROPERTY(QString text READ text CONSTANT FINAL)
    Q_PROPERTY(bool accepted READ accepted WRITE accept NOTIFY changed FINAL)
public:
    LicensePage(const setup::SetupSession& session, const SetupWords& says, QObject* parent)
        : SetupPage(License, parent),
          m_product(says.product()),
          m_text(SetupWords::q(session.licenseText()))
    {}

    QString title() const override { return QObject::tr("License agreement"); }

    QString words() const override
    {
        return QObject::tr("Please review the license terms before installing %1.").arg(m_product);
    }

    QString why() const override { return m_accepted ? QString() : QObject::tr("Accept the license to go on."); }

    QString text() const { return m_text; }

    bool accepted() const { return m_accepted; }

    void accept(bool on);

private:
    QString m_product;
    QString m_text;
    bool m_accepted = false;
};

} // namespace updraft::setup_ui
