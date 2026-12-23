#pragma once
#include "updraft/packager_ui/Export.h"
#include "updraft/packager/Recipe.h"

#include <QCheckBox>
#include <QComboBox>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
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
    QString problem() const;   // "" when it can be made: "Version: use three numbers, like 1.2.0"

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
    void row(const QString &label, QWidget *w, const QString &about = {}, const QString &explanation = {});
    void showRow(QWidget *w, bool on);

    packager::Finding m_found;
    packager::Recipe m_suggested;
    QFormLayout *m_form;
    QLineEdit *m_name, *m_product, *m_version, *m_arguments, *m_folder;
    QLabel *m_guessed;
    QComboBox *m_system, *m_way, *m_start;
    QCheckBox *m_attended, *m_offer;
    bool m_filling = false, m_ownProduct = false;   // the id was typed, so it no longer follows the name
};

} // namespace updraft::packager_ui
