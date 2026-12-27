// +--------------------------------------------------------------------------------------------------+
// | File:        SectionsPage.h                                                                      |
// | Description: The setup wizard's page for choosing which components to install.                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/setup_ui/SectionChoice.h"
#include "updraft/setup_ui/SetupPage.h"
#include "updraft/setup_ui/SetupWords.h"

#include <QList>
#include <QQmlListProperty>

namespace updraft::setup_ui
{

class UPDRAFT_SETUP_UI_EXPORT SectionsPage : public SetupPage
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by SetupWizard")
    Q_PROPERTY(QQmlListProperty<updraft::setup_ui::SectionChoice> choices READ list CONSTANT FINAL)
public:
    SectionsPage(setup::SetupSession& session, const SetupWords& says, QObject* parent);

    QString title() const override { return QObject::tr("Choose components"); }

    QString words() const override { return m_says.sections(); }

    bool leave() override;
    SectionChoice* choice(const QString& key) const;

    QQmlListProperty<SectionChoice> list() { return { this, &m_choices }; }

private:
    setup::SetupSession& m_session;
    SetupWords m_says;
    QList<SectionChoice*> m_choices;
};

} // namespace updraft::setup_ui
