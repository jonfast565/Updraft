#pragma once
#include "updraft/ide_ui/Export.h"
#include "updraft/uds/FormSource.h"

#include <QFrame>
#include <QScrollArea>
#include <QVBoxLayout>

#include <functional>

namespace updraft::ide_ui {

// One field as the wizard draws it. It is there to be picked: its control takes no input.
class UPDRAFT_IDE_UI_EXPORT FieldRow : public QFrame {
    Q_OBJECT
public:
    FieldRow(const uds::FormSource::Field &field, int labelWidth, QWidget *parent = nullptr);
    void setPicked(bool picked);
    bool picked() const { return m_picked; }

signals:
    void pressed();
    void step(int by);      // the arrow keys
    void removeRequested();

protected:
    void mousePressEvent(QMouseEvent *e) override;
    void keyPressEvent(QKeyEvent *e) override;
    void focusInEvent(QFocusEvent *e) override;
    void changeEvent(QEvent *e) override;

private:
    static QWidget *labelled(const uds::FieldIR &f, int labelWidth);
    static QWidget *control(const uds::FieldIR &f);
    void restyle();
    bool m_picked = false, m_styling = false;
};

// The fields of one page, as they will look. One can be picked with the mouse or the arrow keys.
class UPDRAFT_IDE_UI_EXPORT FormCanvas : public QScrollArea {
    Q_OBJECT
public:
    explicit FormCanvas(QWidget *parent = nullptr);
    // nullptr: nothing to show. The rows change when the current event is over: it may be a click on one of them.
    // `shown` is what a person will see of a text of the script.
    void show(const uds::FormSource::Page *page, int picked, const std::function<std::string(const std::string &)> &shown);
    void pick(int field);
    static QString kindName(const std::string &kind);   // "Checkbox"
    int picked() const { return m_picked; }
    const QList<FieldRow *> &rows() { refresh(); return m_rows; }

signals:
    void pickedChanged(int field);
    void removeRequested();

protected:
    void resizeEvent(QResizeEvent *e) override;
    bool eventFilter(QObject *watched, QEvent *e) override;   // its size changes when new rows have found their place

private:
    void refresh();
    int labelWidth() const;    // the labels stand beside their fields, as in the wizard
    void reveal();             // scrolls to the picked row
    QVBoxLayout *m_layout;
    std::vector<uds::FormSource::Field> m_fields;
    bool m_stale = false;
    QList<FieldRow *> m_rows;
    int m_picked = -1;
};

} // namespace updraft::ide_ui
