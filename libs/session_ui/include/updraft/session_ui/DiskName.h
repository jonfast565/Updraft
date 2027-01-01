// +--------------------------------------------------------------------------------------------------+
// | File:        DiskName.h                                                                          |
// | Description: The question for a name: of a new folder, or the new one of something in the folder |
// |              that is shown.                                                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/files/Operation.h"
#include "updraft/session_ui/Export.h"

#include <QObject>
#include <QString>
#include <QtQml/qqmlregistration.h>

#include <functional>
#include <string>

namespace updraft::fleet_ui
{

class DiskFolder;

// The question for a name: of a new folder, or the new one of something in the folder that is shown.
class UPDRAFT_SESSION_UI_EXPORT DiskName : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by DiskDesk")
    Q_PROPERTY(QString title READ title NOTIFY changed FINAL)
    Q_PROPERTY(QString verb READ verb NOTIFY changed FINAL)
    Q_PROPERTY(QString text READ text WRITE setText NOTIFY changed FINAL)
    Q_PROPERTY(QString problem READ problem NOTIFY changed FINAL)
public:
    using Given = std::function<void(const files::Operation&)>;

    using Check = std::function<void(const std::string& path)>; // whether it is there; known() follows

    DiskName(const DiskFolder& folder, Given given, Check check, QObject* parent = nullptr);

    QString title() const;
    QString verb() const;

    QString text() const { return m_text; }

    void setText(const QString& text);
    QString problem() const;

    void ask(const std::string& path, const std::string& system); // "": for a new folder
    void known(const std::string& path, bool there);
    Q_INVOKABLE void give();

signals:
    void changed();
    void asked();

private:
    std::string name() const { return m_text.normalized(QString::NormalizationForm_C).toStdString(); }

    std::string wanted() const; // the whole path
    bool can() const;           // be a name there

    const DiskFolder& m_folder;
    Given m_given;
    Check m_check;
    std::string m_taken; // a path that is there already
    std::string m_path;
    std::string m_system;
    QString m_text;
};

} // namespace updraft::fleet_ui
