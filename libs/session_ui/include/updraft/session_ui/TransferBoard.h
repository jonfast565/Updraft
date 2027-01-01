// +--------------------------------------------------------------------------------------------------+
// | File:        TransferBoard.h                                                                     |
// | Description: What machines do with files, for one machine and for many: each machine with a bar  |
// |              for all of its operations, and below it every operation with a bar of its own,      |
// |              whoever asked for it.                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/files/Listed.h"
#include "updraft/fleet_forms/RowsModel.h"
#include "updraft/session_ui/Export.h"

#include <QHash>
#include <QObject>
#include <QSet>
#include <QString>
#include <QtQml/qqmlregistration.h>

#include <functional>
#include <map>
#include <vector>

namespace updraft::fleet_ui
{

// What machines do with files, for one machine and for many: each machine with a bar for all of its operations, and
// below it every operation with a bar of its own, whoever asked for it. Where the rows come from, and who carries out
// what is clicked, is its owner's: a live session, or the fleet server.
class UPDRAFT_SESSION_UI_EXPORT TransferBoard : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by the window's model")
    Q_PROPERTY(updraft::quick_style::RowsModel* rows READ rows CONSTANT FINAL)
    Q_PROPERTY(QString summary READ summary NOTIFY changed FINAL)  // "2 running, 14 waiting"
    Q_PROPERTY(double progress READ progress NOTIFY changed FINAL) // over all that are not over; -1: none
    Q_PROPERTY(bool empty READ empty NOTIFY changed FINAL)
public:
    enum Ask
    {
        Pause,
        Resume,
        Remove,
        ShowPlace
    };
    Q_ENUM(Ask)

    enum Sign
    {
        NoSign,
        Plus,
        Minus
    };
    Q_ENUM(Sign)

    // What only this computer knows of an operation: what went wrong here, and where its files are.
    struct Here
    {
        QString problem;
        QStringList places;
    };

    using AskHere = std::function<Here(const files::Listed&)>;

    // A machine, and what is said of it when its operations can't be listed one by one.
    struct Machine
    {
        QString id;
        QString name;
        QString line;
        int tone = 1;
        double progress = -1;
        int open = 0;
        int more = 0;          // that it has beside those it lists
        bool listable = false; // its operations can be asked for
        bool mayAlter = false; // every operation, else only one's own
        QString whyNot;        // not even those

        bool operator==(const Machine&) const = default;
    };

    explicit TransferBoard(QObject* parent = nullptr);

    RowsModel* rows() { return &m_rows; }

    QString summary() const;
    double progress() const;

    bool empty() const { return m_machines.empty(); }

    void setHere(AskHere ask) { m_here = std::move(ask); }

    void put(const std::vector<Machine>& machines); // those that are shown, in their order; the others are forgotten

    bool lists(const QString& machine) const { return m_all.contains(machine); }

    std::vector<files::Listed> told(const QString& machine, const std::vector<files::Listed>& rows,
                                    bool all); // those that are over since
    void only(const QString& command);         // the operations of this command, "" = all
    void clear();

    struct Found
    {
        QString machine;
        const files::Listed* one = nullptr;
    };

    Found find(const QString& key) const;
    int travelling() const;                                // of one's own, that need this computer
    Q_INVOKABLE bool isOpen(const QString& machine) const; // its operations are shown
    Q_INVOKABLE void toggle(const QString& key);           // of a machine
    Q_INVOKABLE void ask(const QString& key, int what);

signals:
    void changed();
    void opened(const QString& machine); // its operations are wanted
    void asked(const QString& machine, const updraft::files::Listed& one, int what);

private:
    using Rows = std::map<std::uint64_t, files::Listed>;

    static constexpr std::size_t kFew = 12; // machines that are open from the start

    std::vector<const files::Listed*> shown(const QString& machine) const;
    QVariantMap row(const Machine& machine, const files::Listed& one) const;
    QVariantMap head(const Machine& machine, const std::vector<const files::Listed*>& ones) const;
    static QString counted(int running, int waiting);
    void show();

    std::vector<Machine> m_machines;
    std::map<QString, Rows> m_all;
    std::string m_only;
    QHash<QString, bool> m_open; // as a person wanted it
    RowsModel m_rows;
    AskHere m_here;
};

} // namespace updraft::fleet_ui
