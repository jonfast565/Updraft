// +--------------------------------------------------------------------------------------------------+
// | File:        ReviewDesk.h                                                                        |
// | Description: The second person's decision about one command: all of it, who approved it first,   |
// |              and approve or deny.                                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/console_core/ConsoleCore.h"
#include "updraft/console_core/PendingWatcher.h"
#include "updraft/fleet/CommandReview.h"
#include "updraft/fleet_forms/RowsModel.h"
#include "updraft/fleet_ui/Export.h"
#include "updraft/packager_ui/KeyModel.h"

#include <QVariantList>

namespace updraft::fleet_ui
{

// The second person's decision about one command: all of it, who approved it first, and approve or deny. What is shown
// is what is approved, whatever the server lists meanwhile.
class UPDRAFT_FLEET_UI_EXPORT ReviewDesk : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by RolloutsDesk")
    Q_PROPERTY(QString title READ title NOTIFY asked FINAL)
    Q_PROPERTY(QString first READ first NOTIFY asked FINAL)
    Q_PROPERTY(bool genuine READ genuine NOTIFY asked FINAL)
    Q_PROPERTY(QString note READ note NOTIFY asked FINAL)
    Q_PROPERTY(updraft::quick_style::RowsModel* facts READ facts CONSTANT FINAL) // name, value
    Q_PROPERTY(QVariantList texts READ texts NOTIFY read FINAL)                  // [{name, text}], in full
    Q_PROPERTY(updraft::packager_ui::KeyModel* key READ key CONSTANT FINAL)
    Q_PROPERTY(QString whyNot READ whyNot NOTIFY changed FINAL) // approve; "" when it can be
    Q_PROPERTY(QString whyNotDeny READ whyNotDeny NOTIFY changed FINAL)
    Q_PROPERTY(QString problem READ problem NOTIFY changed FINAL)
public:
    explicit ReviewDesk(ConsoleCore* core, QObject* parent = nullptr);
    void ask(const fleet::CommandReview& review, const std::vector<std::string>& older);

    static void facts(const fleet::CommandReview& review, RowsModel* into,
                      bool withTexts = true); // withTexts: also those that only say a text is shown below
    QString title() const;
    QString first() const;

    bool genuine() const { return m_trouble.isEmpty(); }

    QString note() const;

    RowsModel* facts() { return &m_facts; }

    QVariantList texts() const;

    packager_ui::KeyModel* key() { return &m_key; }

    QString whyNot() const;
    QString whyNotDeny() const;

    QString problem() const { return m_problem; }

    Q_INVOKABLE void approve();
    Q_INVOKABLE void deny(); // for good: the window has asked

    Q_INVOKABLE void close() { m_open = false; }

signals:
    void changed();
    void asked();
    void read(); // what it says is there: at once, or once a key opened the script
    void finished();

private:
    void decide(const PendingWatcher::Outcome& o);
    void open();
    ConsoleCore* m_core;
    std::optional<fleet::CommandReview> m_review;
    std::size_t m_older = 0;
    // m_trouble: why nobody should approve it; m_unread: why its script can't be read
    QString m_trouble;
    QString m_problem;
    QString m_unread;
    RowsModel m_facts;
    packager_ui::KeyModel m_key;
    bool m_open = false;
};

} // namespace updraft::fleet_ui
