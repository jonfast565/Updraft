#pragma once
#include "updraft/ui/Export.h"
#include "updraft/ui/QtAgentClient.h"
#include "updraft/ui_style/EmptyState.h"
#include "updraft/ui_style/Theme.h"

#include <QComboBox>
#include <QDateTime>
#include <QLabel>
#include <QPushButton>
#include <QTableWidget>
#include <QWidget>

namespace updraft::ui {

// What happened on this computer, newest first: the installs, and what the agent noted. The selected line's whole text
// stands under the list.
class UPDRAFT_UI_EXPORT HistoryView : public QWidget {
    Q_OBJECT
public:
    enum class Show { Installs, Problems, All };
    struct Entry {
        QDateTime at;
        QString result, product, what, took, more;   // `more`: the whole text, for the lines under the list
        ui_style::Tone tone = ui_style::Tone::Neutral;
        bool install = false, problem = false;
        QString key;                                 // the same entry after a refresh
    };
    explicit HistoryView(QtAgentClient *agent, QWidget *parent = nullptr);

    QTableWidget *table() const { return m_table; }
    QComboBox *filter() const { return m_filter; }
    QPushButton *olderButton() const { return m_older; }
    QLabel *details() const { return m_details; }

    static Entry install(const QJsonObject &job, const QJsonArray &work);
    static Entry note(const QJsonObject &event);
    static QList<Entry> merged(const QJsonArray &jobs, const QJsonArray &events, const QJsonArray &work, Show show);
    static QDateTime time(const QString &iso);                         // local, invalid when it is none
    static QString when(const QDateTime &t);                           // today's times without the date

private:
    void refresh();
    void refreshDetails();
    void refreshOlder();
    void setRow(int row, const Entry &e);

    static constexpr int kMost = 1000;   // the agent sends no more
    QtAgentClient *m_agent;
    QTableWidget *m_table;
    ui_style::ListStates *m_states;
    QComboBox *m_filter;
    QLabel *m_details, *m_count;
    QPushButton *m_older;
    QList<Entry> m_entries;
};

} // namespace updraft::ui
