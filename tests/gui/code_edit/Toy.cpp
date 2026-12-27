#include "Toy.h"

#include <QTextBlock>
#include <QString>
#include <QtQml/qqmlregistration.h>

Toy::Completions Toy::complete(const QString& script, int position) const
{
    int from = position;

    while (from > 0 && script[from - 1].isLetter())
    {
        --from;
    }

    const QString typed = script.mid(from, position - from);

    Completions completions
    {
        int(typed.size()),
        {}
    };

    for (const char* w : { "alpha", "alps", "beta" })
    {
        if (QString(w).startsWith(typed))
        {
            completions.words << w;
        }
    }

    return completions;
}
