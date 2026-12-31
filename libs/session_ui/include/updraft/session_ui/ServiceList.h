// +--------------------------------------------------------------------------------------------------+
// | File:        ServiceList.h                                                                       |
// | Description: The services of one machine in the console, and which of them whoever sits at it    |
// |              may restart.                                                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/session_ui/Export.h"
#include "updraft/session_ui/ManageList.h"
#include "updraft/manage/Service.h"

#include <QHash>
#include <QTimer>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>
#include <optional>
#include <vector>

namespace updraft::fleet_ui
{

class UPDRAFT_SESSION_UI_EXPORT ServiceList : public ManageList
{
    Q_OBJECT
    QML_ANONYMOUS
public:
    explicit ServiceList(QObject* parent = nullptr);
    void clear() override;
    void put(std::vector<manage::Service> all, const std::string& reason);
    std::optional<manage::Service> one() const;
    // Which of them whoever sits at the machine may restart, and why that can't be changed here.
    QVariantMap peoplesAct() const;
    void setPeoples(const QStringList& names, const QString& whyNot);

    const QStringList& peoples() const { return m_peoples; }

    QString about() const override;
    QVariantList acts() const override;

protected:
    QString chosenWhyNot() const override;

private:
    static Row rowOf(const manage::Service& s);
    static QString startText(manage::AtStart start);

    std::vector<manage::Service> m_services;
    QStringList m_peoples;
    QString m_whyNotPeoples;
};

} // namespace updraft::fleet_ui
