// +--------------------------------------------------------------------------------------------------+
// | File:        PagesDesk.h                                                                         |
// | Description: The custom pages of a script, drawn and changed.                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/ide_ui/Export.h"
#include "updraft/ide_ui/FieldForm.h"
#include "updraft/setup/SetupSession.h"
#include "updraft/uds/FormSource.h"

#include <QString>
#include <QVariantList>

#include <memory>

namespace updraft::ide_ui
{

// The custom pages of a script, drawn and changed. It holds no script of its own: it reads the one it is given and asks
// for line changes, and is given the changed script back.
class UPDRAFT_IDE_UI_EXPORT PagesDesk : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by IdeDesk")
    Q_PROPERTY(QStringList titles READ titles NOTIFY filled FINAL) // of the pages
    Q_PROPERTY(int page READ page NOTIFY filled FINAL)
    Q_PROPERTY(int picked READ picked NOTIFY filled FINAL)       // the field; -1 without any
    Q_PROPERTY(QVariantList rows READ rows NOTIFY redrawn FINAL) // its fields: {entry: ScriptField, note, name}
    Q_PROPERTY(QString program READ program NOTIFY filled FINAL) // the wizard's window title
    Q_PROPERTY(QString heading READ heading NOTIFY filled FINAL) // as a person will see it
    Q_PROPERTY(bool editable READ editable NOTIFY filled FINAL)
    Q_PROPERTY(QString title READ title WRITE setTitle NOTIFY typed FINAL)
    Q_PROPERTY(QString titleProblem READ titleProblem NOTIFY typed FINAL)
    Q_PROPERTY(QString whyNotUp READ whyNotUp NOTIFY filled FINAL)
    Q_PROPERTY(QString whyNotDown READ whyNotDown NOTIFY filled FINAL)
    Q_PROPERTY(QString whyNotRemove READ whyNotRemove NOTIFY filled FINAL)
    Q_PROPERTY(QString said READ said NOTIFY typed FINAL) // why the last change was not made
    Q_PROPERTY(updraft::ide_ui::FieldForm* field READ field CONSTANT FINAL)
public:
    using Judge = std::function<QString(const uds::FormSource::Change&)>; // what is wrong with a change; "" = nothing
    explicit PagesDesk(Judge judge, QObject* parent = nullptr);
    ~PagesDesk() override;
    void setScript(const QString& script); // stays on the page and field it is on
    int pageAt(int line) const;            // -1: none
    void showLine(int line);               // the page and field there
    void commit();                         // takes what is typed and was not left yet

    Q_INVOKABLE void showPage(int page);
    Q_INVOKABLE void addPage();
    Q_INVOKABLE void removePage();
    Q_INVOKABLE void leaveTitle();
    Q_INVOKABLE void addField(const QString& kind); // text, check, dir, combo or radio
    Q_INVOKABLE void pick(int field);

    Q_INVOKABLE void step(int by) { pick(qBound(0, m_field + by, count() - 1)); }

    Q_INVOKABLE void moveTo(int field); // the picked one, to that place

    Q_INVOKABLE void moveBy(int by) { moveTo(m_field + by); }

    Q_INVOKABLE void remove();

    QStringList titles() const;

    int page() const { return m_page; }

    int picked() const { return m_field; }

    int count() const { return at() ? int(at()->fields.size()) : 0; }

    QVariantList rows() const { return m_rows; }

    QString program() const;
    QString heading() const;

    bool editable() const { return at() && at()->editable; }

    QString title() const { return m_title; }

    void setTitle(const QString& t);

    QString titleProblem() const { return m_titleProblem; }

    QString whyNotUp() const;
    QString whyNotDown() const;
    QString whyNotRemove() const;

    QString said() const { return m_said; }

    FieldForm* field() { return &m_form; }

signals:
    void filled();
    void redrawn();
    void typed();
    void fieldAdded(); // its label is to be typed next
    void changed(const std::vector<updraft::uds::FormSource::Edit>& edits);
    void lineWanted(int line); // a page or field was picked here

private:
    static QString q(const std::string& s);

    const uds::FormSource::Page* at() const;
    const uds::FormSource::Field* fieldAt() const;
    QString whyByHand() const;
    void fill();
    void draw();
    void letGo(); // of what is typed, before something else is shown
    bool ask(const uds::FormSource::Change& change);
    void say(const QString& why);

    QString judged(const uds::FieldIR& f) const { return m_judge(m_source->change(m_page, m_field, f)); }

    QString take(const uds::FieldIR& f);

    Judge m_judge;
    std::unique_ptr<uds::FormSource> m_source;
    QString m_script;
    QString m_title;
    QString m_titleProblem;
    QString m_said;
    int m_page = -1;
    int m_field = -1;
    int m_shownPage = -1;
    int m_shownField = -1;
    FieldForm m_form;
    setup::SetupSession m_session; // the wizard's fields ask one; it has no program
    std::vector<uds::FormSource::Field> m_drawn;
    QVariantList m_rows;
};

} // namespace updraft::ide_ui
