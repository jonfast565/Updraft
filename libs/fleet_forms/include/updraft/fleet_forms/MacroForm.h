// +--------------------------------------------------------------------------------------------------+
// | File:        MacroForm.h                                                                         |
// | Description: A desktop macro as a form: its name, display and repeats, a list of steps, and the  |
// |              fields of the chosen step.                                                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet/Macro.h"
#include "updraft/fleet/MacroStep.h"
#include "updraft/fleet_forms/Export.h"
#include "updraft/fleet_forms/RowsModel.h"

#include <QObject>
#include <QString>
#include <QStringList>

#include <functional>
#include <optional>
#include <vector>

namespace updraft::fleet_ui
{

// A desktop macro as a form: its name, display and repeats, a list of steps, and the fields of the chosen step. Each
// field is checked as it is edited, by the rules fleet::Macro reads a file with.
class UPDRAFT_FLEET_FORMS_EXPORT MacroForm : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by DesktopDesk")
    Q_PROPERTY(QString name READ name WRITE setName NOTIFY changed FINAL)
    Q_PROPERTY(QString nameProblem READ nameProblem NOTIFY changed FINAL)
    Q_PROPERTY(QString display READ display WRITE setDisplay NOTIFY changed FINAL)
    Q_PROPERTY(QString displayProblem READ displayProblem NOTIFY changed FINAL)
    Q_PROPERTY(QString repeat READ repeat WRITE setRepeat NOTIFY changed FINAL)
    Q_PROPERTY(QString repeatProblem READ repeatProblem NOTIFY changed FINAL)
    Q_PROPERTY(updraft::quick_style::RowsModel* steps READ steps CONSTANT FINAL)
    Q_PROPERTY(QStringList kinds READ kinds CONSTANT FINAL) // by Kind
    Q_PROPERTY(QString whyNotAdd READ whyNotAdd NOTIFY changed FINAL)
    Q_PROPERTY(QString whyNot READ whyNot NOTIFY changed FINAL)   // it can't be played or kept as it is
    Q_PROPERTY(QString length READ length NOTIFY changed FINAL)   // "3 steps, 1.6 seconds"
    Q_PROPERTY(QString problem READ problem NOTIFY changed FINAL) // with a file, or saving one

    // The chosen step
    Q_PROPERTY(QString chosen READ chosen WRITE setChosen NOTIFY changed FINAL)
    Q_PROPERTY(int kind READ kind NOTIFY changed FINAL) // -1 when none is chosen
    Q_PROPERTY(bool first READ first NOTIFY changed FINAL)
    Q_PROPERTY(bool last READ last NOTIFY changed FINAL)
    Q_PROPERTY(updraft::quick_style::RowsModel* numbers READ numbers CONSTANT FINAL)
    Q_PROPERTY(QStringList buttons READ buttons CONSTANT FINAL)
    Q_PROPERTY(int button READ button NOTIFY changed FINAL)
    Q_PROPERTY(QString text READ text NOTIFY changed FINAL)
    Q_PROPERTY(QString textProblem READ textProblem NOTIFY changed FINAL)
    Q_PROPERTY(QStringList keys READ keys CONSTANT FINAL)
    Q_PROPERTY(int keyAt READ keyAt NOTIFY changed FINAL) // in keys
    Q_PROPERTY(QStringList modifiers READ modifiers CONSTANT FINAL)
    Q_PROPERTY(QList<int> held READ held NOTIFY changed FINAL)    // which of them
    Q_PROPERTY(QString keyText READ keyText NOTIFY changed FINAL) // "Ctrl+Shift+P"
    Q_PROPERTY(QString keyProblem READ keyProblem NOTIFY changed FINAL)
public:
    using Kind = fleet::MacroStep::Kind;

    enum StepKind
    {
        Move = int(Kind::Move),
        Click = int(Kind::Click),
        Wait = int(Kind::Wait),
        Key = int(Kind::Key),
        Text = int(Kind::Text),
        Press = int(Kind::Press),
        Release = int(Kind::Release),
        Scroll = int(Kind::Scroll),
        Drag = int(Kind::Drag)
    };
    Q_ENUM(StepKind)
    using Pick = std::function<QString(bool save, const QString& name)>; // a file; "" = cancelled
    explicit MacroForm(QObject* parent = nullptr);

    void setPick(Pick pick) { m_pick = std::move(pick); }

    void load(const fleet::Macro& m);
    std::optional<fleet::Macro> macro() const; // nothing while whyNot() says so

    bool empty() const { return m_steps.empty() && m_name.isEmpty(); }

    QString name() const { return m_name; }

    void setName(const QString& v)
    {
        m_name = v;
        edited();
    }

    QString nameProblem() const;

    QString display() const { return m_display; }

    void setDisplay(const QString& v)
    {
        m_display = v;
        edited();
    }

    QString displayProblem() const;

    QString repeat() const { return m_repeat; }

    void setRepeat(const QString& v)
    {
        m_repeat = v;
        edited();
    }

    QString repeatProblem() const;

    RowsModel* steps() { return &m_rows; }

    static QStringList kinds();
    QString whyNotAdd() const;

    QString whyNot() const { return m_whyNot; }

    QString length() const;

    QString problem() const { return m_problem; }

    QString chosen() const { return m_chosen; }

    void setChosen(const QString& key);
    int kind() const;

    bool first() const { return at() <= 0; }

    bool last() const { return at() + 1 >= int(m_steps.size()); }

    RowsModel* numbers() { return &m_numbers; }

    static QStringList buttons();
    int button() const;
    QString text() const;
    QString textProblem() const;
    static QStringList keys();
    int keyAt() const;
    static QStringList modifiers();
    QList<int> held() const;
    QString keyText() const;
    QString keyProblem() const;

    Q_INVOKABLE void add(int kind); // after the chosen one
    Q_INVOKABLE void remove();
    Q_INVOKABLE void move(int by);
    Q_INVOKABLE void setNumber(const QString& field, const QString& text);
    Q_INVOKABLE void setButton(int index);
    Q_INVOKABLE void setText(const QString& text);
    Q_INVOKABLE void setKey(int index);
    Q_INVOKABLE void toggleModifier(int index);
    Q_INVOKABLE void record(const QString& combo); // as KeyRecorder heard it
    Q_INVOKABLE void open();                       // a macro file, in place of what is here
    Q_INVOKABLE void save();

signals:
    void changed();

private:
    struct Field
    {
        const char* name;
        const char* label;
        const char* unit;
        fleet::Macro::Number rule;
        double scale;
        double fleet::MacroStep::* real;
        int fleet::MacroStep::* whole;
    };

    struct Step
    {
        QString key;
        fleet::MacroStep step;
        QHash<QString, QString> typed;
    }; // typed: the numbers as they were written, right or wrong

    static QString capital(QString s);
    static QString keyName(std::uint16_t usage);
    static QString plain(double v);

    static const std::vector<Field>& fieldsOf(Kind kind);
    static QString numberProblem(fleet::Macro::Number rule, double scale = 1);
    static bool numbersHold(const Step& s);
    static std::optional<double> number(const QString& text, fleet::Macro::Number rule, double scale = 1);
    static QString shown(const fleet::KeyCombo& keys);
    static QString words(const fleet::MacroStep& s);
    int at() const; // the chosen one, -1 for none

    const Step* now() const { return at() < 0 ? nullptr : &m_steps[std::size_t(at())]; }

    Step* now() { return at() < 0 ? nullptr : &m_steps[std::size_t(at())]; }

    QString problemOf(const Step& s) const;
    fleet::Macro built() const;
    void edited();
    void showNumbers();
    QString judge(const std::optional<fleet::Macro::Fault>& held) const;

    Pick m_pick;
    QString m_name;
    QString m_display = QStringLiteral("0");
    QString m_repeat = QStringLiteral("1");
    QString m_chosen;
    QString m_problem;
    QString m_whyNot;
    std::vector<Step> m_steps;
    RowsModel m_rows;
    RowsModel m_numbers;
    int m_nextKey = 0;
};

} // namespace updraft::fleet_ui
