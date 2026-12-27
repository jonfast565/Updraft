// +--------------------------------------------------------------------------------------------------+
// | File:        BuildForm.h                                                                         |
// | Description: What a package is made of and where it goes.                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/ide_ui/FileAsk.h"
#include "updraft/ide_ui/ScriptBuild.h"

#include <QObject>
#include <QStringList>
#include <QtQml/qqmlregistration.h>

namespace updraft::ide_ui
{

// What a package is made of and where it goes.
class UPDRAFT_IDE_UI_EXPORT BuildForm : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by IdeDesk")
    Q_PROPERTY(QString payload READ payload WRITE setPayload NOTIFY changed FINAL)
    Q_PROPERTY(QString payloadProblem READ payloadProblem NOTIFY changed FINAL)
    Q_PROPERTY(QStringList platforms READ platforms CONSTANT FINAL)
    Q_PROPERTY(int platform READ platform WRITE setPlatform NOTIFY changed FINAL)
    Q_PROPERTY(QString folder READ folder WRITE setFolder NOTIFY changed FINAL)
    Q_PROPERTY(QString folderProblem READ folderProblem NOTIFY changed FINAL)
    Q_PROPERTY(QString fileName READ fileName NOTIFY changed FINAL)
    Q_PROPERTY(bool replaces READ replaces NOTIFY changed FINAL) // there is such a file already
    Q_PROPERTY(QString whyNot READ whyNot NOTIFY changed FINAL)
public:
    explicit BuildForm(QObject* parent = nullptr)
        : QObject(parent),
          m_ask(FileAsk::native())
    {}

    void begin(const ScriptBuild::Script& script, const QString& platform, const QString& folder);

    void setAsk(FileAsk::Ask ask) { m_ask = std::move(ask); }

    QString payload() const { return m_payload; }

    void setPayload(const QString& path);
    QString payloadProblem() const;
    static QStringList platforms();

    int platform() const { return m_platform; }

    void setPlatform(int i);
    QString platformId() const;

    QString folder() const { return m_folder; }

    void setFolder(const QString& path);
    QString folderProblem() const;

    QString fileName() const { return m_fileName; }

    QString file() const { return folder().trimmed() + u'/' + m_fileName; }

    bool replaces() const;
    QString whyNot() const; // it can't be built; "" when it can
    ScriptBuild::Script script() const;

    Q_INVOKABLE void choosePayload();
    Q_INVOKABLE void chooseFolder();

signals:
    void changed();

private:
    void name();
    bool within() const; // the package would have itself in it
    FileAsk::Ask m_ask;
    ScriptBuild::Script m_script;
    QString m_payload;
    QString m_folder;
    QString m_fileName;
    int m_platform = 0;
};

} // namespace updraft::ide_ui
