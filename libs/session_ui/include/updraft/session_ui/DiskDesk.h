// +--------------------------------------------------------------------------------------------------+
// | File:        DiskDesk.h                                                                          |
// | Description: The disks of one machine, live, without its window: looks around, gets and sends    |
// |              files, and has the machine copy, move and delete them.                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/file_session/Transfers.h"
#include "updraft/file_session/ViewerSession.h"
#include "updraft/session_ui/DiskFolder.h"
#include "updraft/session_ui/DiskName.h"
#include "updraft/session_ui/DiskQueue.h"
#include "updraft/session_ui/Export.h"
#include "updraft/session_ui/SessionDesk.h"

#include <QTimer>
#include <QUrl>

#include <map>

namespace updraft::fleet_ui
{

// The disks of one machine, live, without its window: looks around, gets and sends files, and has the machine copy,
// move and delete them. What it is asked to do stands in the machine's own queue, which goes on without this window.
class UPDRAFT_SESSION_UI_EXPORT DiskDesk : public SessionDesk
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by SessionWindows")
    Q_PROPERTY(bool change READ change WRITE setChange NOTIFY changed FINAL) // what to ask for
    Q_PROPERTY(bool mayChange READ mayChange NOTIFY changed FINAL)           // what the session has
    Q_PROPERTY(updraft::fleet_ui::DiskFolder* folder READ folder CONSTANT FINAL)
    Q_PROPERTY(updraft::fleet_ui::DiskQueue* queue READ queue CONSTANT FINAL)
    Q_PROPERTY(
        QVariantList places READ places NOTIFY changed FINAL) // {text, path, glyph}: disks, and where people look
    Q_PROPERTY(QVariantList crumbs READ crumbs NOTIFY changed FINAL) // {text, path}: the way to this folder
    Q_PROPERTY(QString stats READ stats NOTIFY statsChanged FINAL)
    Q_PROPERTY(QString said READ said NOTIFY changed FINAL)
    Q_PROPERTY(int saidTone READ saidTone NOTIFY changed FINAL)
    Q_PROPERTY(QString whyNotGet READ whyNotGet NOTIFY changed FINAL)
    Q_PROPERTY(QString whyNotChange READ whyNotChange NOTIFY changed FINAL) // nothing at all here
    Q_PROPERTY(QString whyNotPut READ whyNotPut NOTIFY changed FINAL)       // nothing new in this folder
    Q_PROPERTY(QString whyNotTake READ whyNotTake NOTIFY changed FINAL)     // not with what is ticked
    Q_PROPERTY(QString whyNotRename READ whyNotRename NOTIFY changed FINAL)
    Q_PROPERTY(QString carried READ carried NOTIFY changed FINAL) // what is to be copied or moved, "" = nothing
    Q_PROPERTY(QString whyNotCopyHere READ whyNotCopyHere NOTIFY changed FINAL)
    Q_PROPERTY(updraft::fleet_ui::DiskName* naming READ naming CONSTANT FINAL)
public:
    DiskDesk(ConsoleCore* core, const QString& machine, const QString& machineName, const QString& store,
             QSettings* settings = nullptr, QObject* parent = nullptr);
    ~DiskDesk() override;

    bool change() const { return m_askChange; }

    void setChange(bool on);

    bool mayChange() const { return m_live && m_welcome.change; }

    DiskFolder* folder() { return &m_folder; }

    DiskQueue* queue() { return &m_queue; }

    QVariantList places() const;
    QVariantList crumbs() const;

    QString stats() const { return m_stats; }

    QString said() const { return m_said; }

    int saidTone() const { return m_saidTone; }

    QString whyNotGet() const;
    QString whyNotChange() const;
    QString whyNotPut() const;
    QString whyNotTake() const;
    QString whyNotRename() const;
    QString carried() const;
    QString whyNotCopyHere() const;

    DiskName* naming() { return &m_naming; }

    bool live() const override { return m_live; }

    // Where files come from and go to on this computer; "" or nothing: the person thought better of it.
    struct Choose
    {
        std::function<QStringList()> files;
        std::function<QString(const QString& title)> folder;
    };

    void setChoose(Choose choose) { m_choose = std::move(choose); }

    Q_INVOKABLE void go(const QString& path);
    Q_INVOKABLE void openRow(const QString& key); // a folder is gone into
    Q_INVOKABLE void up();
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void get();
    Q_INVOKABLE void sendFiles();
    Q_INVOKABLE void sendFolder();
    Q_INVOKABLE void sendUrls(const QList<QUrl>& urls); // dropped here
    Q_INVOKABLE void carry();                           // what is ticked: then a folder is looked for
    Q_INVOKABLE void dropCarried();
    Q_INVOKABLE void putHere(bool move);
    Q_INVOKABLE void askNewFolder();
    Q_INVOKABLE void askRename();
    Q_INVOKABLE void askDelete();
    Q_INVOKABLE void pause(const QString& operation);
    Q_INVOKABLE void resume(const QString& operation);
    Q_INVOKABLE void remove(const QString& operation);
    Q_INVOKABLE void showPlace(const QString& operation); // in the file manager of this computer

signals:
    void statsChanged();

protected:
    fleet::BuiltCommand command(const fleet::SessionGrant& common, std::int64_t lastSerial) override;
    void connectTo(std::unique_ptr<sealed::Link> link, const fleet::SessionGrant& grant,
                   sealed::Handshake::KeyPair keys, const std::string& knownKey) override;

    bool connected() const override { return m_session != nullptr; }

    void accepted() override;
    void requested() override;

    void hangUp() override { m_session->end(); }

    void drop() override;
    QString reason(const QString& code) const override;
    QString howToCompare(const QString& code, const QString& print) const override;
    QString liveHint(bool capturing) const override;
    QString lost() const override;

private:
    using Change = files::Messages::Change;
    using Viewer = file_session::ViewerSession;

    static std::string storeOf(const QString& folder, const QString& machine);

    Viewer::Events events();
    void onWelcome(const files::Messages::Welcome& welcome);
    void onEntries(std::uint32_t id, std::vector<files::Entry> all, const QString& code);
    void onRows(const std::vector<files::Listed>& rows, bool all);
    void onDone(std::uint32_t id, const QString& code);
    void onMeasured(const files::Messages::Measured& measured, const QString& code);
    void showStats();
    void say(const QString& text, int tone);
    std::vector<std::string> pickedPaths() const;
    void add(const files::Operation& op, const std::vector<std::string>& mine = {});
    void alter(const QString& operation, Change change);
    void send(const QStringList& files);
    // Runs it with `replace` once the person said so, or at once when nothing is there already.
    void unlessThere(const std::vector<std::string>& names, const std::function<void(bool replace)>& go);
    void askToReplace(const QStringList& there, const QString& where, const std::function<void(bool replace)>& go);

    file_session::Transfers m_transfers;
    DiskFolder m_folder;
    DiskQueue m_queue;
    DiskName m_naming;
    Choose m_choose;
    QTimer m_tick;
    QTimer m_again; // the folder is read once more, when several things are done in it
    files::Messages::Welcome m_welcome;
    std::vector<files::Entry> m_roots;
    std::vector<std::string> m_carried;
    std::vector<std::string> m_deleting; // that are being counted
    std::uint32_t m_asked = 0;           // the number of the question for a folder
    std::uint32_t m_askedRoots = 0;
    std::uint32_t m_measuring = 0;
    QString m_stats;
    QString m_said;
    int m_saidTone = 1;
    bool m_askChange = false;
    bool m_live = false;
    std::int64_t m_ends = 0;
    std::unique_ptr<Viewer> m_session; // last: its thread uses the ones above
};

} // namespace updraft::fleet_ui
