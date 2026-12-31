// +--------------------------------------------------------------------------------------------------+
// | File:        ProcessList.h                                                                       |
// | Description: The running processes of a machine as the console shows them, with their load and   |
// |              what can be done.                                                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/session_ui/Export.h"
#include "updraft/session_ui/ManageList.h"
#include "updraft/manage/ViewerSession.h"

#include <QVariantList>
#include <QtQml/qqmlregistration.h>

namespace updraft::fleet_ui
{

class UPDRAFT_SESSION_UI_EXPORT ProcessList : public ManageList
{
    Q_OBJECT
    QML_ANONYMOUS
public:
    explicit ProcessList(QObject* parent = nullptr);
    void clear() override;
    void put(manage::ViewerSession::Processes all,
             const std::string& reason); // the load is worked out from two of these
    std::optional<manage::Process> one() const;
    QString about() const override;
    QVariantList acts() const override;

protected:
    QString chosenWhyNot() const override;

private:
    static QString key(const manage::Process& p) { return QString::number(p.pid) + u'/' + QString::number(p.started); }

    manage::ViewerSession::Processes m_last;
};

} // namespace updraft::fleet_ui
