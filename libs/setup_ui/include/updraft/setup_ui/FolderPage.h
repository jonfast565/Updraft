// +--------------------------------------------------------------------------------------------------+
// | File:        FolderPage.h                                                                        |
// | Description: The setup wizard's page for choosing the installation folder, with the space there  |
// |              and what is wrong with it.                                                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/setup_ui/SetupPage.h"
#include "updraft/setup_ui/SetupWords.h"

#include <functional>

namespace updraft::setup_ui
{

class UPDRAFT_SETUP_UI_EXPORT FolderPage : public SetupPage
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by SetupWizard")
    Q_PROPERTY(QString path READ path WRITE setPath NOTIFY changed FINAL)
    Q_PROPERTY(QString space READ space NOTIFY changed FINAL)
    Q_PROPERTY(QString problem READ why NOTIFY changed FINAL)
public:
    using Pick = std::function<QString(const QString& from)>;
    FolderPage(setup::SetupSession& session, const SetupWords& says, const Pick& pick, QObject* parent);

    QString title() const override { return QObject::tr("Installation folder"); }

    QString words() const override { return QObject::tr("Choose the folder to install %1 in.").arg(m_product); }

    QString why() const override { return m_problem; }

    QString path() const { return m_path; }

    QString space() const { return m_space; }

    void setPath(const QString& path);
    void enter() override;
    bool leave() override;
    void look() override;
    Q_INVOKABLE void browse();

private:
    setup::SetupSession& m_session;
    const Pick& m_pick;
    QString m_product;
    QString m_path;
    QString m_space;
    QString m_problem;
    bool m_chosen = false; // typed or picked, so no longer the script's
};

} // namespace updraft::setup_ui
