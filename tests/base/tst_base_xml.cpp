#include "updraft/base/XmlWriter.h"

#include <QRandomGenerator>
#include <QXmlStreamWriter>
#include <QtTest>

using updraft::base::XmlWriter;

// Drives XmlWriter and QXmlStreamWriter through the same random calls and requires the same bytes and error state.
class TstBaseXml : public QObject {
    Q_OBJECT
private slots:
    void writesWhatQtWrote()
    {
        const QStringList pieces = {"a", "Zz", " ", "<", ">", "&", "\"", "'", "\t", "\n", "\r", "]]>", "\x01", "\x0b", "\x7f", "\u00e9",
                                    "\u2028", "\uFFFE", "\uFFFD", "\U0001F600", "&amp;", "plain text"};
        QRandomGenerator rng(1219);
        const auto text = [&] {
            std::string s;
            for (int i = int(rng.bounded(6)); i > 0; --i) s += pieces[int(rng.bounded(pieces.size()))].toStdString();
            return s;
        };
        for (int round = 0; round < 20000; ++round) {
            const bool fmt = rng.bounded(2) == 1;
            QByteArray qout;
            QXmlStreamWriter q(&qout);
            q.setAutoFormatting(fmt);
            XmlWriter s(fmt);
            int depth = 0;
            bool inTag = false;
            if (rng.bounded(2)) { q.writeStartDocument(); s.startDocument(); }
            if (rng.bounded(3) == 0) { q.writeDTD(QStringLiteral("<!DOCTYPE plist>")); s.dtd("<!DOCTYPE plist>"); }
            for (int step = int(rng.bounded(30)); step > 0; --step) {
                const std::string name = std::string("e") + char('a' + rng.bounded(4));
                const std::string t = text();
                switch (rng.bounded(7)) {
                case 0: q.writeStartElement(QString::fromStdString(name)); s.startElement(name); ++depth; inTag = true; break;
                case 1: q.writeEmptyElement(QString::fromStdString(name)); s.emptyElement(name); inTag = true; break;
                case 2:
                    if (!inTag) break;
                    q.writeAttribute(QString::fromStdString(name), QString::fromStdString(t));
                    s.attribute(name, t);
                    break;
                case 3: q.writeCharacters(QString::fromStdString(t)); s.characters(t); inTag = false; break;
                case 4: q.writeTextElement(QString::fromStdString(name), QString::fromStdString(t)); s.textElement(name, t); inTag = false; break;
                case 5:
                    if (depth == 0) break;
                    q.writeEndElement(); s.endElement(); --depth; inTag = false;
                    break;
                case 6:
                    if (!inTag || depth == 0) break;
                    q.writeDefaultNamespace(QStringLiteral("urn:x")); s.defaultNamespace("urn:x");
                    break;
                }
            }
            q.writeEndDocument();
            s.endDocument();
            QCOMPARE(QByteArray::fromStdString(s.text()), qout);
            QCOMPARE(s.hasError(), q.hasError());
        }
    }
};

QTEST_GUILESS_MAIN(TstBaseXml)
#include "tst_base_xml.moc"
