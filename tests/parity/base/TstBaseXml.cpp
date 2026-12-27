#include "Gen.h"
#include "support/Test.h"
#include "updraft/base/Plist.h"
#include "updraft/base/Xml.h"
#include "updraft/base/XmlElement.h"

#include <QProcess>
#include <QRandomGenerator>
#include <QTemporaryDir>
#include <QXmlStreamReader>
#include <QtCore>
#include <QByteArray>
#include <QString>

using updraft::base::Plist;
using updraft::base::Xml;
using updraft::base::XmlElement;

namespace
{

// Reads a document with Qt's parser, an independent check of what pugixml wrote.
bool readWithQt(const std::string& doc, XmlElement* out, QString* why)
{
    QXmlStreamReader r(QByteArray::fromStdString(doc));

    std::vector<XmlElement> stack;
    while (!r.atEnd())
    {
        r.readNext();

        if (r.isStartElement())
        {
            XmlElement e
            {
                r.qualifiedName().toString().toStdString(),
                {},
                {},
                {}
            };

            for (const QXmlStreamAttribute& a : r.attributes())
            {
                e.attributes.emplace_back(a.qualifiedName().toString().toStdString(),
                                          a.value().toString().toStdString());
            }

            for (const QXmlStreamNamespaceDeclaration& n : r.namespaceDeclarations())
            {
                e.attributes.emplace_back(n.prefix().isEmpty() ? "xmlns"
                                                               : "xmlns:" + n.prefix().toString().toStdString(),
                                          n.namespaceUri().toString().toStdString());
            }

            stack.push_back(std::move(e));
        }
        else if (r.isCharacters() && !stack.empty() && !r.isWhitespace())
        {
            stack.back().text += r.text().toString().toStdString();
        }
        else if (r.isCharacters() && !stack.empty() && r.isWhitespace())
        {
            stack.back().text += r.text().toString().toStdString(); // trimmed below once we know it held children
        }
        else if (r.isEndElement())
        {
            XmlElement e = std::move(stack.back());
            stack.pop_back();

            if (!e.children.empty())
            {
                e.text.clear(); // indentation between children
            }

            if (stack.empty())
            {
                *out = std::move(e);
            }
            else
            {
                stack.back().children.push_back(std::move(e));
            }
        }
    }

    *why = r.errorString();
    return !r.hasError();
}

bool same(const XmlElement& a, const XmlElement& b)
{
    if (a.name != b.name || a.text != b.text || a.attributes != b.attributes || a.children.size() != b.children.size())
    {
        return false;
    }

    for (std::size_t i = 0; i < a.children.size(); ++i)
    {
        if (!same(a.children[i], b.children[i]))
        {
            return false;
        }
    }

    return true;
}

}

class TstBaseXml : public QObject
{
public:
    void writtenTreesReadBackTheSame()
    {
        Gen g(2026);
        for (int round = 0; round < 5000; ++round)
        {
            const XmlElement root = g.tree(3);
            std::string error;
            const std::string doc = Xml::write(root, &error);
            REQUIRE_MESSAGE(!doc.empty(), error.c_str());
            REQUIRE(doc.rfind("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n", 0) == 0);
            XmlElement viaQt;
            XmlElement viaPugi;
            QString why;
            REQUIRE_MESSAGE(readWithQt(doc, &viaQt, &why), qPrintable(why + "\n" + QString::fromStdString(doc)));
            REQUIRE_MESSAGE(same(root, viaQt), doc.c_str());
            REQUIRE_MESSAGE(Xml::read(doc, &viaPugi, &error), error.c_str());

            if (!root.children.empty() || !root.text.empty())
            {
                REQUIRE_MESSAGE(same(root, viaPugi), doc.c_str());
            }
        }
    }

    void plistsAreWhatLaunchdReads()
    {
        const Plist p(
            Plist::Dict
            {
                { "Label", "com.acme.a & b <x>" },
                { "ProgramArguments", Plist::strings({ "/opt/a b/x", "--flag=\"q\"", "\u00e9\U0001F600" }) },
                { "RunAtLoad", Plist::boolean(true) },
                { "KeepAlive", Plist::boolean(false) },
                { "Umask", Plist::integer(18) },
                { "Nested", Plist::Dict{ { "Hour", Plist::integer(-3) }, { "Empty", Plist::Array{} } } }
            });
        std::string error;
        const std::string xml = p.toXml(&error);
        REQUIRE_MESSAGE(!xml.empty(), error.c_str());
        REQUIRE(
            xml.find(
                "<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" \"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">") !=
            std::string::npos);
        XmlElement root;
        QString why;
        REQUIRE_MESSAGE(readWithQt(xml, &root, &why), qPrintable(why));
        UPDRAFT_COMPARE(root.name, std::string("plist"));
        UPDRAFT_COMPARE(root.children.at(0).children.at(1).text, std::string("com.acme.a & b <x>"));
        UPDRAFT_COMPARE(root.children.at(0).children.at(5).name, std::string("true"));
        REQUIRE((Plist(Plist::Dict{ { "Label", "bad\x01" } }).toXml(&error).empty() && !error.empty()));
#ifdef __APPLE__
        // the program that reads them agrees, and sees the values we put in
        QTemporaryDir dir;
        const QString file = dir.filePath("t.plist");
        QFile f(file);
        REQUIRE(f.open(QIODevice::WriteOnly));
        f.write(QByteArray::fromStdString(xml));
        f.close();
        QProcess lint;
        lint.start("/usr/bin/plutil", { "-lint", file });
        REQUIRE(lint.waitForFinished());
        REQUIRE_MESSAGE(lint.exitCode() == 0, lint.readAllStandardOutput().constData());
        QProcess get;
        get.start("/usr/bin/plutil", { "-extract", "ProgramArguments.2", "raw", "-o", "-", file });
        REQUIRE(get.waitForFinished());
        UPDRAFT_COMPARE(QString::fromUtf8(get.readAllStandardOutput()).trimmed(),
                        QString::fromUtf8("\u00e9\U0001F600"));
        get.start("/usr/bin/plutil", { "-extract", "Label", "raw", "-o", "-", file });
        REQUIRE(get.waitForFinished());
        UPDRAFT_COMPARE(QString::fromUtf8(get.readAllStandardOutput()).trimmed(), QString("com.acme.a & b <x>"));
#endif
    }
};

UPDRAFT_CASE(TstBaseXml, writtenTreesReadBackTheSame)
UPDRAFT_CASE(TstBaseXml, plistsAreWhatLaunchdReads)
