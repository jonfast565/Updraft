#pragma once
#include "updraft/packager_ui/Export.h"
#include "updraft/packager/Recipe.h"

#include <QCheckBox>
#include <QComboBox>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QVariantMap>
#include <QWidget>

#include <optional>

namespace updraft::packager_ui {

// How something found is packaged, filled in as far as it can be. It shows only what matters for that kind of file.
class UPDRAFT_PACKAGER_UI_EXPORT RecipeForm : public QWidget {
    Q_OBJECT
public:
    explicit RecipeForm(QWidget *parent = nullptr);

    void setFinding(const packager::Finding &found);
    const packager::Finding &finding() const { return m_found; }
    packager::Recipe recipe() const;
    // What the person changed from the suggestion and would want again for the next version: name, ID, arguments, attended.
    QVariantMap corrections() const;
    void correct(const QVariantMap &last);   // from last time: filled in, and said so
    QString appKey() const;                  // the same for every version of what was found; "" when nothing tells it apart
    QString problem() const;   // "" when it can be made: "Version: use three numbers, like 1.2.0"

    QLabel *fromLastTime() const { return m_last; }
    QPushButton *suggestionButton() const { return m_undo; }
    QLineEdit *name() const { return m_name; }
    QLineEdit *product() const { return m_product; }
    QLineEdit *version() const { return m_version; }
    QComboBox *system() const { return m_system; }
    QComboBox *way() const { return m_way; }
    QLineEdit *arguments() const { return m_arguments; }
    QCheckBox *attended() const { return m_attended; }
    QLineEdit *folder() const { return m_folder; }
    QComboBox *start() const { return m_start; }
    QCheckBox *offer() const { return m_offer; }

signals:
    void changed();

private:
    void fillWays();
    void showWhatMatters();
    QString suggestedArguments() const;
    void row(const QString &label, QWidget *w, const QString &about = {}, const QString &explanation = {});
    void showRow(QWidget *w, bool on);

    packager::Finding m_found;
    packager::Recipe m_suggested;
    QFormLayout *m_form;
    QLineEdit *m_name, *m_product, *m_version, *m_arguments, *m_folder;
    QLabel *m_guessed, *m_last;
    QPushButton *m_undo;
    QWidget *m_lastRow;
    QComboBox *m_system, *m_way, *m_start;
    QCheckBox *m_attended, *m_offer;
    bool m_filling = false, m_ownProduct = false;   // the id was typed, so it no longer follows the name
};

} // namespace updraft::packager_ui
