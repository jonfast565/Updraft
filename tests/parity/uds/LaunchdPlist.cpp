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
    QXmlStreamWriter writer(&out);

    writer.setAutoFormatting(true);
    writer.writeStartDocument();
    writer.writeDTD(QStringLiteral(
        "<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" \"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">"));
    writer.writeStartElement(QStringLiteral("plist"));
    writer.writeAttribute(QStringLiteral("version"), QStringLiteral("1.0"));
    writer.writeStartElement(QStringLiteral("dict"));
    writer.writeTextElement(QStringLiteral("key"), QStringLiteral("Label"));
    writer.writeTextElement(QStringLiteral("string"), label);
    writer.writeTextElement(QStringLiteral("key"), QStringLiteral("ProgramArguments"));
    writer.writeStartElement(QStringLiteral("array"));

    for (const QString& s : argv)
    {
        writer.writeTextElement(QStringLiteral("string"), s);
    }

    writer.writeEndElement();
    rest(writer);
    writer.writeEndElement();
    writer.writeEndElement();
    writer.writeEndDocument();
    return out;
}

} // namespace reference
