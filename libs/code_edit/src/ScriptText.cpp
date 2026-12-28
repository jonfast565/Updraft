#include "updraft/code_edit/ScriptText.h"

#include <QCryptographicHash>
#include <QStringDecoder>

namespace updraft::code_edit
{

ScriptText::Loaded ScriptText::load(const QByteArray& file, Eol whenNoLines)
{
    Loaded loaded;
    loaded.eol = whenNoLines;

    const auto refuse = [&loaded](const QString& why)
    {
        loaded.error = why;
        return loaded;
    };

    if (file.size() > kMaxOpen)
    {
        return refuse(QStringLiteral("It is too large for a script (%1 KiB).").arg(file.size() / 1024));
    }

    if (file.startsWith("\xFF\xFE") || file.startsWith("\xFE\xFF"))
    {
        return refuse(QStringLiteral("It is UTF-16 text. Save it as UTF-8 first."));
    }

    loaded.bom = file.startsWith("\xEF\xBB\xBF");

    const QByteArray body = loaded.bom ? file.mid(3) : file;
    QStringDecoder decoder(QStringDecoder::Utf8,
                           QStringDecoder::Flag::Stateless | QStringDecoder::Flag::ConvertInitialBom);
    QString text = decoder(body);

    if (decoder.hasError() || body.contains('\0'))
    {
        return refuse(QStringLiteral("It is not UTF-8 text."));
    }

    const qsizetype crlf = body.count("\r\n");
    const qsizetype lf = body.count('\n') - crlf;
    const qsizetype cr = body.count('\r') - crlf;

    if (crlf + lf + cr > 0)
    {
        loaded.eol = crlf > lf + cr ? Eol::Crlf : Eol::Lf;
    }

    text.replace(QLatin1String("\r\n"), QLatin1String("\n")).replace(u'\r', u'\n');

    if ((crlf > 0) + (lf > 0) + (cr > 0) > 1 || cr > 0)
    {
        loaded.note =
            QStringLiteral("Its lines ended in different ways; now they all end in %1.").arg(eolName(loaded.eol));
    }

    loaded.text = text;

    // the few characters a text document keeps for itself would come back as something else
    const QTextDocument doc(text);
    QByteArray plain = body;

    plain.replace("\r\n", "\n").replace('\r', '\n');

    if (bytes(doc, Eol::Lf) != plain)
    {
        return refuse(QStringLiteral("It holds characters this editor can't keep (such as U+2029)."));
    }

    return loaded;
}

// toRawText, not toPlainText: the latter turns no-break spaces into spaces and line separators into new lines.
QByteArray ScriptText::bytes(const QTextDocument& doc, Eol eol)
{
    QString raw = doc.toRawText();

    raw.replace(QChar::ParagraphSeparator, eol == Eol::Crlf ? QStringLiteral("\r\n") : QStringLiteral("\n"));
    return raw.toUtf8();
}

QString ScriptText::fingerprint(const QByteArray& body)
{
    return QString::fromLatin1(QCryptographicHash::hash(body, QCryptographicHash::Sha256).toHex());
}

} // namespace updraft::code_edit
