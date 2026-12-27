#include "Mutator.h"

#include "../support/Corpus.h"
#include "../support/QtFuzzSupport.h"
#include "reference/QtCompiler.h"
#include "support/TestUtil.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/ScratchDir.h"
#include "updraft/base/Sha256.h"
#include "updraft/package/ZstdCompressor.h"
#include "updraft/package/ZstdDecompressor.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QtCore>
#include <QStringList>
#include <QString>

using namespace updraft;
using namespace updraft::test::corpus;

Mutator::Mutator(const Corpus& c)
{
    for (const auto& [id, data] : c.blobs)
    {
        if (m_words.size() > 20000)
        {
            break;
        }

        for (const QString& w :
             QString::fromStdString(data).split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts))
        {
            if (w.size() < 40)
            {
                m_words << w;
            }
        }
    }

    if (m_words.isEmpty())
    {
        m_words << "x";
    }
}

std::string Mutator::mutate(QRandomGenerator& rng, const std::string& source) const
{
    QString s = QString::fromStdString(source);

    for (int n = rng.bounded(4u) == 0 ? 2 : 1; n > 0; --n)
    {
        s = once(rng, s);
    }

    if (rng.bounded(3u) == 0)
    {
        return ::mutate(rng, s.toUtf8()).toStdString();
    }

    return s.toStdString();
}

QString Mutator::once(QRandomGenerator& rng, const QString& s) const
{
    static const QStringList tricky =
    {
        "\u0130",     "\u0131", "\u00df", "\u212a", "\u017f", "\u00e9",
        "\U0001F600", "\t",     "\"",     "'",      "`",      "$",
        "$$",         "${",     "}",      "/",      "..",     "%1",
        "\\",         "|",      "&&",     "||",     "!",      "\u00a0",
        "\u3000",     ";",      "#",      "\r\n",   "\n"
    };

    QStringList lines = s.split(u'\n');

    const int li = lines.isEmpty() ? 0 : int(rng.bounded(quint32(lines.size())));
    switch (rng.bounded(7u))
    {
    case 0:
        if (!lines.isEmpty())
        {
            lines.removeAt(li);
        }

        break;
    case 2:
        if (!lines.isEmpty())
        {
            lines.insert(li, lines[li]);
        }

        break;
    case 3:
        if (!lines.isEmpty())
        {
            lines.insert(li, m_words[rng.bounded(quint32(m_words.size()))] + u' ' +
                                 m_words[rng.bounded(quint32(m_words.size()))]);
        }

        break;
    default:
    {
        if (lines.isEmpty())
        {
            break;
        }

        QStringList w = lines[li].split(u' ');

        const int wi = int(rng.bounded(quint32(w.size())));
        const quint32 k = rng.bounded(4u);
        if (k == 0)
        {
            w[wi] = m_words[rng.bounded(quint32(m_words.size()))];
        }
        else if (k == 1)
        {
            w[wi] = rng.bounded(2u) ? w[wi].toUpper() : w[wi].toLower();
        }
        else
        {
            w[wi].insert(int(rng.bounded(quint32(w[wi].size() + 1))), tricky[rng.bounded(quint32(tricky.size()))]);
        }

        lines[li] = w.join(u' ');
    }
    }

    return lines.join(u'\n');
}
