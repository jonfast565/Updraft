#pragma once
#include "updraft/packager_ui/Export.h"
#include "updraft/packager_ui/KeyModel.h"
#include "updraft/packager_ui/PathPicker.h"

class QSettings;

namespace updraft::packager_ui {

// Where the result goes: a file in a folder, or a signed release in an update folder or on GitHub.
class UPDRAFT_PACKAGER_UI_EXPORT OutputModel : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by PackagerDesk")
    Q_PROPERTY(bool release READ release WRITE setRelease NOTIFY changed FINAL)
    Q_PROPERTY(QStringList places READ places CONSTANT FINAL)
    Q_PROPERTY(int place READ place WRITE setPlace NOTIFY changed FINAL)                 // of a release: into places
    Q_PROPERTY(bool onGitHub READ onGitHub NOTIFY changed FINAL)                         // as a release there, not in an update folder
    Q_PROPERTY(QString folder READ folder WRITE setFolder NOTIFY changed FINAL)          // of packages, or the update folder
    Q_PROPERTY(QString folderProblem READ folderProblem NOTIFY changed FINAL)
    Q_PROPERTY(QString repo READ repo WRITE setRepo NOTIFY changed FINAL)
    Q_PROPERTY(QString repoProblem READ repoProblem NOTIFY changed FINAL)
    Q_PROPERTY(QString token READ token WRITE setToken NOTIFY changed FINAL)
    Q_PROPERTY(QString tokenProblem READ tokenProblem NOTIFY changed FINAL)
    Q_PROPERTY(bool tokenSaved READ tokenSaved NOTIFY changed FINAL)
    Q_PROPERTY(QString notes READ notes WRITE setNotes NOTIFY changed FINAL)
    Q_PROPERTY(updraft::packager_ui::KeyModel *key READ key CONSTANT FINAL)
public:
    enum Place { UpdateFolder, GitHub };
    Q_ENUM(Place)
    explicit OutputModel(QObject *parent = nullptr);

    void setPick(PathPicker::Ask pick);
    void setGitHub(const std::string &api);              // whose token is used
    void suggestRepo(const QString &repo) { if (!repo.isEmpty()) setRepo(repo); }
    void refresh();                                      // a key or a token may have been saved elsewhere
    void restore(const QSettings &from);
    void remember(QSettings &in) const;                  // folders and where the key file is; the key itself only in the system's secret store
    QString saveToken();                                 // a typed one goes to the secret store; why not, or ""
    QString problem() const;                             // "" when it is filled in
    QString destination() const;                         // "Signs and publishes to GitHub acme/app"
    static QString shown(const QString &path);           // as people write it: "~/Downloads"

    bool release() const { return m_release; }
    void setRelease(bool on) { put(&m_release, on); }
    QStringList places() const { return {tr("Update folder"), tr("GitHub")}; }
    int place() const { return m_place; }
    void setPlace(int place) { put(&m_place, place); }
    bool onGitHub() const { return m_release && m_place == GitHub; }
    QString folder() const { return m_release ? m_updates : m_folder; }
    void setFolder(const QString &f) { put(m_release ? &m_updates : &m_folder, f); }
    QString folderProblem() const;                       // once something is typed; so are the next two
    QString repo() const { return m_repo; }
    void setRepo(const QString &r) { put(&m_repo, r.trimmed()); }
    QString repoProblem() const;
    QString token() const { return m_token; }
    void setToken(const QString &t) { put(&m_token, t.trimmed()); }
    QString tokenProblem() const;
    bool tokenSaved() const { return m_tokenSaved; }
    QString notes() const { return m_notes; }
    void setNotes(const QString &n) { put(&m_notes, n); }
    KeyModel *key() { return &m_key; }

    Q_INVOKABLE void chooseFolder();

signals:
    void changed();

private:
    template <class T> void put(T *field, const T &value)
    {
        if (*field == value) return;
        *field = value;
        emit changed();
    }
    KeyModel m_key;
    PathPicker::Ask m_pick;
    std::string m_api;
    QString m_folder, m_updates, m_repo, m_token, m_notes;
    bool m_release = false, m_tokenSaved = false;
    int m_place = UpdateFolder;
};

} // namespace updraft::packager_ui
