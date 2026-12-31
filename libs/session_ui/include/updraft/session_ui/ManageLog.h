// +--------------------------------------------------------------------------------------------------+
// | File:        ManageLog.h                                                                         |
// | Description: The log is not shown but searched: the machine looks, and sends the newest lines    |
// |              that match.                                                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/session_ui/Export.h"
#include "updraft/session_ui/ManageList.h"
#include "updraft/manage/LogFilter.h"
#include "updraft/manage/Messages.h"

#include <QHash>
#include <QTimer>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>
#include <vector>

namespace updraft::fleet_ui
{

// The log is not shown but searched: the machine looks, and sends the newest lines that match.
class UPDRAFT_SESSION_UI_EXPORT ManageLog : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by ManageDesk")
    Q_PROPERTY(updraft::quick_style::RowsModel* rows READ rows CONSTANT FINAL) // cells, tone
    Q_PROPERTY(QVariantList columns READ columns CONSTANT FINAL)
    Q_PROPERTY(QStringList levels READ levels CONSTANT FINAL)
    Q_PROPERTY(int level READ level WRITE setLevel NOTIFY changed FINAL)
    Q_PROPERTY(QStringList times READ times CONSTANT FINAL)
    Q_PROPERTY(int time READ time WRITE setTime NOTIFY changed FINAL)
    Q_PROPERTY(QStringList sources READ sources NOTIFY sourcesChanged FINAL)
    Q_PROPERTY(QString source READ source WRITE setSource NOTIFY changed FINAL)
    Q_PROPERTY(QString text READ text WRITE setText NOTIFY changed FINAL)
    Q_PROPERTY(bool follow READ follow WRITE setFollow NOTIFY changed FINAL)
    Q_PROPERTY(QString chosen READ chosen NOTIFY changed FINAL)
    Q_PROPERTY(QString about READ about NOTIFY changed FINAL)
    Q_PROPERTY(bool busy READ busy NOTIFY changed FINAL)           // the machine is looking
    Q_PROPERTY(double progress READ progress NOTIFY changed FINAL) // of the search, 0 to 1; -1 = not known yet
    Q_PROPERTY(QString reached READ reached NOTIFY changed FINAL)  // "Back to 14:02"
    Q_PROPERTY(QString nothing READ nothing NOTIFY changed FINAL)  // what to say when no line was found
    Q_PROPERTY(bool more READ more NOTIFY changed FINAL)           // older ones match too, and can be asked for
    Q_PROPERTY(updraft::fleet_ui::ManageList::State state READ state NOTIFY changed FINAL)
    Q_PROPERTY(QString note READ note NOTIFY changed FINAL)
public:
    explicit ManageLog(QObject* parent = nullptr);

    RowsModel* rows() { return &m_rows; }

    QVariantList columns() const;
    static QStringList levels();
    static QStringList times();

    int level() const { return int(m_filter.level); }

    void setLevel(int level);
    int time() const;
    void setTime(int index);

    QStringList sources() const { return m_sources; }

    void setSources(const std::vector<std::string>& all);

    QString source() const { return QString::fromStdString(m_filter.source); }

    void setSource(const QString& source);

    QString text() const { return QString::fromStdString(m_filter.text); }

    void setText(const QString& text);

    bool follow() const { return m_filter.follow; }

    void setFollow(bool on);

    QString chosen() const { return m_chosen; }

    QString about() const;

    bool busy() const { return m_busy; }

    double progress() const { return m_reached ? m_progress : -1; }

    QString reached() const { return m_reached ? tr("Back to %1").arg(backTo()) : QString(); }

    QString nothing() const;

    bool more() const { return m_cut && m_filter.most < manage::LogFilter::kMost; }

    ManageList::State state() const;
    QString note() const;

    const manage::LogFilter& filter() const { return m_filter; }

    Q_INVOKABLE void choose(const QString& key);
    Q_INVOKABLE void showMore();
    Q_INVOKABLE void search(); // now, not in a moment

    Q_INVOKABLE void finish()
    {
        if (m_busy)
        {
            emit enough(m_id);
        }
    } // show what was found so far

    void searched(const manage::Messages::Progress& p);
    void asked(std::uint32_t id); // the search now runs under this number; 0: it does not
    void add(const manage::Messages::Lines& lines);
    void done(std::uint32_t id, const std::string& reason);
    void clear();

signals:
    void changed();
    void sourcesChanged();
    void wanted();                 // ask the machine for filter()
    void enough(std::uint32_t id); // tell it to end the search

private:
    static constexpr int kKeep = 5000; // while it follows
    void again();
    void show();
    QString backTo() const;
    manage::LogFilter m_filter;
    QStringList m_sources;
    QTimer m_soon;
    RowsModel m_rows;
    QList<QVariantMap> m_shown; // the newest first
    QHash<QString, manage::LogLine> m_lines;
    std::uint64_t m_next = 0;
    std::uint64_t m_left = 0;
    std::uint32_t m_id = 0;
    QString m_chosen;
    QString m_failed;
    bool m_busy = false;
    bool m_cut = false;
    bool m_early = false;
    std::uint64_t m_reached = 0; // milliseconds, by the machine's clock
    double m_progress = 0;
};

} // namespace updraft::fleet_ui
