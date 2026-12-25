#pragma once
#include "updraft/fleet_ui/RowsModel.h"
#include "updraft/manage/ViewerSession.h"

#include <QHash>
#include <QTimer>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

namespace updraft::fleet_ui {

// The services or the processes of one machine as a table: searched, sorted, one of them chosen, and what can be done with that one.
class UPDRAFT_FLEET_UI_EXPORT ManageList : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by ManageDesk")
    Q_PROPERTY(updraft::quick_style::RowsModel *rows READ rows CONSTANT FINAL)   // cells, tone
    Q_PROPERTY(QVariantList columns READ columns CONSTANT FINAL)              // {text, chars}
    Q_PROPERTY(int sort READ sort NOTIFY changed FINAL)
    Q_PROPERTY(bool down READ down NOTIFY changed FINAL)
    Q_PROPERTY(QString search READ search WRITE setSearch NOTIFY changed FINAL)
    Q_PROPERTY(QString chosen READ chosen NOTIFY changed FINAL)
    Q_PROPERTY(QString about READ about NOTIFY changed FINAL)                 // all of the chosen one, to be read and copied
    Q_PROPERTY(QVariantList acts READ acts NOTIFY changed FINAL)              // {op, text, why}; why it can't be, "" when it can
    Q_PROPERTY(State state READ state NOTIFY changed FINAL)
    Q_PROPERTY(QString note READ note NOTIFY changed FINAL)                   // why there is nothing, or that it is not all
public:
    enum State { Loading, Filled, Empty, NoMatch, Failed };
    Q_ENUM(State)
    struct Column { QString text; int chars; bool number = false; };

    RowsModel *rows() { return &m_rows; }
    QVariantList columns() const;
    int sort() const { return m_sort; }
    bool down() const { return m_down; }
    QString search() const { return m_search; }
    void setSearch(const QString &text);
    QString chosen() const { return m_chosen; }
    virtual QString about() const = 0;
    virtual QVariantList acts() const = 0;
    State state() const;
    QString note() const { return m_note; }
    virtual void clear();                               // as before the first answer
    void setDoing(const QString &whyNot);               // why nothing can be done at all: only looking, or something runs already
    Q_INVOKABLE void sortBy(int column);
    Q_INVOKABLE void choose(const QString &key);

signals:
    void changed();

protected:
    // `sorted`: what each column is sorted by.
    struct Row { QString key; QStringList cells; QVariantList sorted; int tone = 1; QString also; };   // also: searched too
    ManageList(QList<Column> columns, int sort, bool down, QObject *parent);
    void fill(QList<Row> rows, const std::string &reason);
    virtual QString chosenWhyNot() const = 0;           // of the chosen one alone
    QVariantMap act(const char *op, const QString &text, const QString &whyNot = {}) const;
    QString m_chosen, m_whyNot;

private:
    void show();
    QList<Column> m_columns;
    QList<Row> m_all;
    RowsModel m_rows;
    int m_sort;
    bool m_down, m_loaded = false, m_failed = false;
    QString m_search, m_note;
};

class UPDRAFT_FLEET_UI_EXPORT ServiceList : public ManageList {
    Q_OBJECT
    QML_ANONYMOUS
public:
    explicit ServiceList(QObject *parent = nullptr);
    void clear() override;
    void put(std::vector<manage::Service> all, const std::string &reason);
    std::optional<manage::Service> one() const;
    // Which of them whoever sits at the machine may restart, and why that can't be changed here.
    QVariantMap peoplesAct() const;
    void setPeoples(const QStringList &names, const QString &whyNot);
    const QStringList &peoples() const { return m_peoples; }
    QString about() const override;
    QVariantList acts() const override;

protected:
    QString chosenWhyNot() const override;

private:
    std::vector<manage::Service> m_services;
    QStringList m_peoples;
    QString m_whyNotPeoples;
};

class UPDRAFT_FLEET_UI_EXPORT ProcessList : public ManageList {
    Q_OBJECT
    QML_ANONYMOUS
public:
    explicit ProcessList(QObject *parent = nullptr);
    void clear() override;
    void put(manage::ViewerSession::Processes all, const std::string &reason);   // the load is worked out from two of these
    std::optional<manage::Process> one() const;
    QString about() const override;
    QVariantList acts() const override;

protected:
    QString chosenWhyNot() const override;

private:
    static QString key(const manage::Process &p) { return QString::number(p.pid) + u'/' + QString::number(p.started); }
    manage::ViewerSession::Processes m_last;
};

// The log is not shown but searched: the machine looks, and sends the newest lines that match.
class UPDRAFT_FLEET_UI_EXPORT ManageLog : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by ManageDesk")
    Q_PROPERTY(updraft::quick_style::RowsModel *rows READ rows CONSTANT FINAL)   // cells, tone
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
    Q_PROPERTY(bool busy READ busy NOTIFY changed FINAL)                      // the machine is looking
    Q_PROPERTY(double progress READ progress NOTIFY changed FINAL)            // of the search, 0 to 1; -1 = not known yet
    Q_PROPERTY(QString reached READ reached NOTIFY changed FINAL)             // "Back to 14:02"
    Q_PROPERTY(QString nothing READ nothing NOTIFY changed FINAL)             // what to say when no line was found
    Q_PROPERTY(bool more READ more NOTIFY changed FINAL)                      // older ones match too, and can be asked for
    Q_PROPERTY(updraft::fleet_ui::ManageList::State state READ state NOTIFY changed FINAL)
    Q_PROPERTY(QString note READ note NOTIFY changed FINAL)
public:
    explicit ManageLog(QObject *parent = nullptr);
    RowsModel *rows() { return &m_rows; }
    QVariantList columns() const;
    static QStringList levels();
    static QStringList times();
    int level() const { return int(m_filter.level); }
    void setLevel(int level);
    int time() const;
    void setTime(int index);
    QStringList sources() const { return m_sources; }
    void setSources(const std::vector<std::string> &all);
    QString source() const { return QString::fromStdString(m_filter.source); }
    void setSource(const QString &source);
    QString text() const { return QString::fromStdString(m_filter.text); }
    void setText(const QString &text);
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
    const manage::LogFilter &filter() const { return m_filter; }

    Q_INVOKABLE void choose(const QString &key);
    Q_INVOKABLE void showMore();
    Q_INVOKABLE void search();                          // now, not in a moment
    Q_INVOKABLE void finish() { if (m_busy) emit enough(m_id); }   // show what was found so far
    void searched(const manage::Messages::Progress &p);
    void asked(std::uint32_t id);                       // the search now runs under this number; 0: it does not
    void add(const manage::Messages::Lines &lines);
    void done(std::uint32_t id, const std::string &reason);
    void clear();

signals:
    void changed();
    void sourcesChanged();
    void wanted();                                      // ask the machine for filter()
    void enough(std::uint32_t id);                      // tell it to end the search

private:
    static constexpr int kKeep = 5000;                  // while it follows
    void again();
    void show();
    QString backTo() const;
    manage::LogFilter m_filter;
    QStringList m_sources;
    QTimer m_soon;
    RowsModel m_rows;
    QList<QVariantMap> m_shown;                         // the newest first
    QHash<QString, manage::LogLine> m_lines;
    std::uint64_t m_next = 0, m_left = 0;
    std::uint32_t m_id = 0;
    QString m_chosen, m_failed;
    bool m_busy = false, m_cut = false, m_early = false;
    std::uint64_t m_reached = 0;                        // milliseconds, by the machine's clock
    double m_progress = 0;
};

} // namespace updraft::fleet_ui
