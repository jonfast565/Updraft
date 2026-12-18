#pragma once
#include "updraft/setup/SetupSession.h"
#include "updraft/setup_ui/Export.h"

#include <QWizard>
#include <QUrl>
#include <functional>
#include <atomic>

class QThread;

namespace updraft::setup_ui {

// Installs the wizard's translation for `language` ("de", "fr_CA", "es-ES"...; empty = system locale) into the
// application. Returns false when there is none (the wizard stays English). Call before creating the wizard.
UPDRAFT_SETUP_UI_EXPORT bool installTranslations(const QString &language);

// The graphical front-end for a SetupSession. Pages follow the script's `Page` directives
// (welcome, license, directory, components, instfiles, finish); a script without any gets the standard sequence.
class UPDRAFT_SETUP_UI_EXPORT SetupWizard : public QWizard {
    Q_OBJECT
public:
    enum Mode { Install, Uninstall, Modify, Repair };   // Modify / Repair: the session was loaded with loadForMaintenance()
    SetupWizard(setup::SetupSession &session, Mode mode, QWidget *parent = nullptr);
    ~SetupWizard() override;

    const uds::RunResult &result() const { return m_result; }
    bool finished() const { return m_finished; }
    int installPageId() const { return m_installPage; }

    // Called by the install page; also usable from tests.
    void startRun();
    void requestCancel() { m_cancel = true; }
    bool cancelRequested() const { return m_cancel; }

    // The activity log: every step, DetailPrint line and the outcome, "HH:mm:ss text" (what Copy / Save write).
    QStringList logLines() const { return m_logLines; }
    QString logFile() const;                      // --log FILE, "" when none
    bool saveLog(const QString &path) const;
    void saveLogInteractive();                    // asks pickSavePath for a file, then saves
    // Overridable so tests (and headless runs) don't block on the file dialog.
    std::function<QString()> pickSavePath;
    // Opens a follow-up link (Windows Default Apps settings); replaceable so tests can see what would open.
    std::function<void(const QUrl &)> openUrl;

signals:
    void runFinished(bool ok);
    void detailLine(const QString &line);         // from the install thread (untimestamped)
    void logLineAdded(const QString &stampedLine); // the same line once recorded in logLines()
    void progressChanged(int value, int max, const QString &text);
    void stepProgressChanged(qint64 done, qint64 total, const QString &item);   // bytes inside the current step

protected:
    void changeEvent(QEvent *e) override;

private:
    class Worker;
    void buildPages(Mode mode);
    void applyStyle();   // the shared style sheet, rebuilt from the palette (light / dark)
    bool m_styling = false;
    QStringList m_logLines;

    setup::SetupSession &m_session;
    Mode m_mode;
    uds::RunResult m_result;
    bool m_finished = false;
    std::atomic<bool> m_cancel{false};
    int m_installPage = -1;
    QThread *m_thread = nullptr;
};

} // namespace updraft::setup_ui
