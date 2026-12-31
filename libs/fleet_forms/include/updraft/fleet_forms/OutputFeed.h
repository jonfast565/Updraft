// +--------------------------------------------------------------------------------------------------+
// | File:        OutputFeed.h                                                                        |
// | Description: What one machine printed for one command: asked for from where the last page ended  |
// |              until it is over, and what has to be said about it.                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet_forms/Export.h"
#include "updraft/fleet_forms/CollectedFiles.h"
#include "updraft/fleet_forms/PrivateScripts.h"
#include "updraft/fleet_forms/QtFleetClient.h"
#include "updraft/ui_style/Theme.h"

#include <QtQml/qqmlregistration.h>

namespace updraft::fleet_ui
{

// What one machine printed for one command: asked for from where the last page ended until it is over, and what has to
// be said about it. Whoever owns it says when to ask again.
class UPDRAFT_FLEET_FORMS_EXPORT OutputFeed : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by the desk of a page")
    Q_PROPERTY(QJsonArray chunks READ chunks NOTIFY grew FINAL) // for OutputDocument
    Q_PROPERTY(QString blank READ blank NOTIFY changed FINAL)   // in place of the text while there is none
    Q_PROPERTY(QString note READ note NOTIFY changed FINAL)
    Q_PROPERTY(int noteTone READ noteTone NOTIFY changed FINAL)
    Q_PROPERTY(QString sealNote READ sealNote NOTIFY changed FINAL) // about its encryption, "" for nothing to say
    Q_PROPERTY(int sealTone READ sealTone NOTIFY changed FINAL)
    Q_PROPERTY(bool locked READ locked NOTIFY changed FINAL)     // encrypted, and no key here opens it
    Q_PROPERTY(bool hasFiles READ hasFiles NOTIFY changed FINAL) // all of the files it sent are here
public:
    explicit OutputFeed(QtFleetClient* client, QObject* parent = nullptr);
    void show(const QString& command, const QString& machine); // "" for nothing
    void setJob(const QJsonObject& job);                       // what its machine reported last
    void poll();

    QString command() const { return m_command; }

    QString machine() const { return m_machine; }

    QJsonArray chunks() const { return m_chunks; }

    QString text() const; // as it is shown
    QString blank() const;
    QString note() const;
    int noteTone() const;

    QString sealNote() const { return itsRuns() ? QString() : sealNoteOf(m_sealed, m_tried); }

    static QString
    sealNoteOf(const QString& sealed,
               bool tried); // tried: keys came since, so the usual words would hide that they did not help

    int sealTone() const { return int(sealToneOf(m_sealed)); }

    static ui_style::Tone sealToneOf(const QString& sealed); // of an answer's "sealed"

    bool locked() const { return m_sealed == u"no-key" && !itsRuns(); }

    bool hasFiles() const { return m_final && !m_files.isEmpty(); }

    CollectedFiles files() const;
    bool hasPictures() const; // the agent's summary says there are VM screens

    bool over() const { return m_final; }

    Q_INVOKABLE void openKey() { emit m_client->keyWanted(); }

    Q_INVOKABLE void saveFiles()
    {
        if (hasFiles())
        {
            emit filesWanted();
        }
    }

signals:
    void changed();
    void grew();
    void filesWanted();

private:
    bool itsRuns() const; // it is a schedule: each run has output of its own
    void again();
    void fetch();
    void askWhoApproved();
    void take(const QJsonObject& page);

    QtFleetClient* m_client;
    QString m_command;
    QString m_machine;
    QString m_sealed;
    QString m_removed;
    QString m_problem;
    QJsonObject m_job;
    QJsonArray m_chunks;
    QByteArray m_files;
    qint64 m_after = 0;
    bool m_tried = false; // keys were added while this was open
    // whether automation approved it, once that was looked at: then only the server can open what it wrote
    bool m_judged = false;
    bool m_automatic = false;
    bool m_known = false;
    bool m_final = false;
    bool m_cut = false;
    bool m_inFlight = false;
    int m_generation = 0; // answers about something else are dropped
};

} // namespace updraft::fleet_ui
