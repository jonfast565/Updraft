// +--------------------------------------------------------------------------------------------------+
// | File:        KeyModel.h                                                                          |
// | Description: Which key signs, without a window.                                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/keys/KeyRef.h"
#include "updraft/packager_ui/Export.h"

#include <QObject>
#include <QStringList>
#include <QtQml/qqmlregistration.h>

#include <functional>

namespace updraft::packager_ui
{

// Which key signs, without a window. One saved on this computer is used without a word. Only when there is none, or it
// does not do, a file is asked for, and may be saved for the next time.
class UPDRAFT_PACKAGER_UI_EXPORT KeyModel : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by whatever approves")
    Q_PROPERTY(bool saved READ saved NOTIFY changed FINAL) // the saved key is the one that signs
    Q_PROPERTY(bool asks READ asks NOTIFY changed FINAL)   // the person has to choose, or may
    Q_PROPERTY(bool ready READ ready NOTIFY changed FINAL)
    Q_PROPERTY(QString file READ file NOTIFY changed FINAL)       // the picked file's name, "" for none
    Q_PROPERTY(QString problem READ problem NOTIFY changed FINAL) // with the picked file
    Q_PROPERTY(QString note READ note NOTIFY changed FINAL)       // why the saved key is not used
    Q_PROPERTY(QString other READ other NOTIFY changed FINAL) // what the button for another way says, "" for no button
    Q_PROPERTY(bool mayRemember READ mayRemember NOTIFY changed FINAL)
    Q_PROPERTY(bool remember READ remember WRITE setRemember NOTIFY changed FINAL)
public:
    using Pick = std::function<QString()>;
    explicit KeyModel(QObject* parent = nullptr);

    keys::KeyRef key() const; // none while there is no usable one

    void setPick(Pick pick) { m_pick = std::move(pick); } // asks for a file; "" = cancelled

    void begin();      // a new question: whatever is saved now, no file from before
    void offerOther(); // the saved one did not do: another may be chosen until begin()

    void refresh() { look(); } // one may have been saved or taken away elsewhere

    QString accepted(); // saves the picked key if that is ticked; why not, or ""

    bool saved() const { return m_saved; }

    bool asks() const { return !m_saved || m_offers; }

    bool ready() const { return !key().none(); }

    QString file() const;

    QString problem() const { return m_problem; }

    QString note() const { return m_note; }

    QString other() const;
    bool mayRemember() const;

    bool remember() const { return m_remember; }

    void setRemember(bool on);

    Q_INVOKABLE void choose();
    Q_INVOKABLE void use(const QString& path);
    Q_INVOKABLE void switchOver(); // between the saved key and a file

signals:
    void changed();

private:
    void look();
    Pick m_pick;
    QString m_path;
    QString m_problem;
    QString m_note;
    bool m_offers = false;
    // m_wantsFile: the person asked for another key
    bool m_there = false;
    bool m_saved = false;
    bool m_wantsFile = false;
    bool m_remember = true;
};

} // namespace updraft::packager_ui
