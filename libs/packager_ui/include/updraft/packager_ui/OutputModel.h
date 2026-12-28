// +--------------------------------------------------------------------------------------------------+
// | File:        OutputModel.h                                                                       |
// | Description: Where the result goes: a file in a folder, or a signed release in an update folder, |
// |              on GitHub or on a fleet server.                                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/packager_ui/Export.h"
#include "updraft/packager_ui/KeyModel.h"
#include "updraft/packager_ui/PathPicker.h"
#include "updraft/publish/ServerPublisher.h"

class QSettings;

namespace updraft::packager_ui
{

// Where the result goes: a file in a folder, or a signed release in an update folder, on GitHub or on a fleet server.
class UPDRAFT_PACKAGER_UI_EXPORT OutputModel : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by PackagerDesk")
    Q_PROPERTY(bool release READ release WRITE setRelease NOTIFY changed FINAL)
    Q_PROPERTY(QStringList places READ places CONSTANT FINAL)
    Q_PROPERTY(int place READ place WRITE setPlace NOTIFY changed FINAL) // of a release: into places
    Q_PROPERTY(bool onGitHub READ onGitHub NOTIFY changed FINAL)         // as a release there
    Q_PROPERTY(bool onServer READ onServer NOTIFY changed FINAL)         // into the update folder of a fleet server
    Q_PROPERTY(bool inFolder READ inFolder NOTIFY changed FINAL)         // on this computer
    Q_PROPERTY(bool consoles READ consoles CONSTANT FINAL) // the server is the one the console is signed in to
    Q_PROPERTY(QString server READ server WRITE setServer NOTIFY changed FINAL)
    Q_PROPERTY(QString serverProblem READ serverProblem NOTIFY changed FINAL)
    Q_PROPERTY(QString session READ session WRITE setSession NOTIFY changed
                   FINAL) // its token, as typed: kept only while this runs
    Q_PROPERTY(QString folder READ folder WRITE setFolder NOTIFY changed FINAL) // of packages, or the update folder
    Q_PROPERTY(QString folderProblem READ folderProblem NOTIFY changed FINAL)
    Q_PROPERTY(QString repo READ repo WRITE setRepo NOTIFY changed FINAL)
    Q_PROPERTY(QString repoProblem READ repoProblem NOTIFY changed FINAL)
    Q_PROPERTY(QString token READ token WRITE setToken NOTIFY changed FINAL)
    Q_PROPERTY(QString tokenProblem READ tokenProblem NOTIFY changed FINAL)
    Q_PROPERTY(bool tokenSaved READ tokenSaved NOTIFY changed FINAL)
    Q_PROPERTY(QString notes READ notes WRITE setNotes NOTIFY changed FINAL)
    Q_PROPERTY(updraft::packager_ui::KeyModel* key READ key CONSTANT FINAL)
public:
    enum Place
    {
        UpdateFolder,
        GitHub,
        FleetServer
    };

    // The fleet server a console is signed in to, asked anew each time. `why`: it may not publish there.
    struct Console
    {
        publish::ServerPublisher::Place at;
        QString why;
    };
    Q_ENUM(Place)
    explicit OutputModel(QObject* parent = nullptr);

    void setPick(PathPicker::Ask pick);
    void setGitHub(const std::string& api); // whose token is used

    void setConsole(std::function<Console()> console) { m_console = std::move(console); }

    publish::ServerPublisher::Place serverPlace() const; // where a release goes, and by which right

    void suggestRepo(const QString& repo)
    {
        if (!repo.isEmpty())
        {
            setRepo(repo);
        }
    }

    void refresh(); // a key or a token may have been saved elsewhere
    void restore(const QSettings& from);
    void remember(
        QSettings& in) const;    // folders and where the key file is; the key itself only in the system's secret store
    QString saveToken();         // a typed one goes to the secret store; why not, or ""
    QString problem() const;     // "" when it is filled in
    QString destination() const; // "Signs and publishes to GitHub acme/app"
    static QString shown(const QString& path); // as people write it: "~/Downloads"

    bool release() const { return m_release; }

    void setRelease(bool on) { put(&m_release, on); }

    QStringList places() const { return { tr("Update folder"), tr("GitHub"), tr("Fleet server") }; }

    int place() const { return m_place; }

    void setPlace(int place) { put(&m_place, place); }

    bool onGitHub() const { return m_release && m_place == GitHub; }

    bool onServer() const { return m_release && m_place == FleetServer; }

    bool inFolder() const { return !onGitHub() && !onServer(); }

    bool consoles() const { return bool(m_console); }

    QString server() const { return m_console ? QString::fromStdString(m_console().at.server) : m_server; }

    void setServer(const QString& address) { put(&m_server, address.trimmed()); }

    QString serverProblem() const; // once something is typed

    QString session() const { return m_session; }

    void setSession(const QString& t) { put(&m_session, t.trimmed()); }

    QString folder() const { return m_release ? m_updates : m_folder; }

    void setFolder(const QString& f) { put(m_release ? &m_updates : &m_folder, f); }

    QString folderProblem() const; // once something is typed; so are the next two

    QString repo() const { return m_repo; }

    void setRepo(const QString& r) { put(&m_repo, r.trimmed()); }

    QString repoProblem() const;

    QString token() const { return m_token; }

    void setToken(const QString& t) { put(&m_token, t.trimmed()); }

    QString tokenProblem() const;

    bool tokenSaved() const { return m_tokenSaved; }

    QString notes() const { return m_notes; }

    void setNotes(const QString& n) { put(&m_notes, n); }

    KeyModel* key() { return &m_key; }

    Q_INVOKABLE void chooseFolder();

signals:
    void changed();

private:
    template <class T>
    void put(T* field, const T& value)
    {
        if (*field == value)
        {
            return;
        }

        *field = value;

        emit changed();
    }

    KeyModel m_key;
    PathPicker::Ask m_pick;
    std::function<Console()> m_console;
    std::string m_api;
    QString m_folder;
    QString m_updates;
    QString m_repo;
    QString m_token;
    QString m_notes;
    QString m_server;
    QString m_session;
    bool m_release = false;
    bool m_tokenSaved = false;
    int m_place = UpdateFolder;
};

} // namespace updraft::packager_ui
