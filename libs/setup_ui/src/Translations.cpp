#include "updraft/setup_ui/Translations.h"

#include <QCoreApplication>
#include <QLocale>
#include <QTranslator>

#include <memory>

namespace updraft::setup_ui
{

bool Translations::install(const QString& language)
{
#ifdef UPDRAFT_HAVE_TRANSLATIONS
    static std::unique_ptr<QTranslator> current;

    if (current)
    {
        QCoreApplication::removeTranslator(current.get());
        current.reset();
    }

    QString lang = (language.isEmpty() ? QLocale::system().name() : language).toLower().replace(u'-', u'_');
    for (;;)
    {
        auto translator = std::make_unique<QTranslator>();
        if (translator->load(QStringLiteral(":/updraft/i18n/setup_ui_%1.qm").arg(lang)))
        {
            QCoreApplication::installTranslator(translator.get());
            current = std::move(translator);
            return true;
        }

        const int cut = lang.lastIndexOf(u'_');

        if (cut < 0)
        {
            return false;
        }

        lang.truncate(cut);
    }
#else
    Q_UNUSED(language);
    return false;
#endif
}

} // namespace updraft::setup_ui
