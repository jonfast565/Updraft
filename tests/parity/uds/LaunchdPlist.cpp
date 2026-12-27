#include "LaunchdPlist.h"

#include "updraft/base/Xml.h"
#include "updraft/base/XmlElement.h"

#include <QDir>
#include <QProcess>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QXmlStreamReader>
#include <QXmlStreamWriter>
#include <cmath>
#include <QtCore>
#include <functional>
#include <QByteArray>
#include <QString>
#include <QStringList>

namespace reference
{

QByteArray LaunchdPlist::build(const QString& label, const QStringList& argv,
                               const std::function<void(QXmlStreamWriter&)>& rest)
{
    QByteArray out;
    QXmlStreamWriter w(&out);
    w.setAutoFormatting(true);
    w.writeStartDocument();
    w.writeDTD(QStringLiteral(
        "<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" \"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">"));
    w.writeStartElement(QStringLiteral("plist"));
    w.writeAttribute(QStringLiteral("version"), QStringLiteral("1.0"));
    w.writeStartElement(QStringLiteral("dict"));
    w.writeTextElement(QStringLiteral("key"), QStringLiteral("Label"));
    w.writeTextElement(QStringLiteral("string"), label);
    w.writeTextElement(QStringLiteral("key"), QStringLiteral("ProgramArguments"));
    w.writeStartElement(QStringLiteral("array"));

    for (const QString& s : argv)
    {
        w.writeTextElement(QStringLiteral("string"), s);
    }

    w.writeEndElement();
    rest(w);
    w.writeEndElement();
    w.writeEndElement();
    w.writeEndDocument();
    return out;
}

} // namespace reference
