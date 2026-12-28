#include "TrapScripts.h"

#include "support/ListOps.h"
#include "support/TextOps.h"
#include "updraft/base/Text.h"

#include <doctest/doctest.h>

#include <cerrno>
#include <cmath>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

using namespace updraft;

std::vector<std::string> TrapScripts::all()
{
    std::vector<std::string> out;

    for (const std::string& body : bodies())
    {
        ::updraft::test::ListOps::append(
            out,
            {
                ::updraft::base::Text::qtArg(
                  std::string("Product \"p\"\nName \"N\u00e9\"\nVersion \"1.2.3\"\nVar A\nVar B\nVar C\n"
                              "Section \"s\" S1\n%1\nSectionEnd\n"),
                  body)
            });
    }

    return out;
}

std::vector<std::string> TrapScripts::values()
{
    return
    {
        "", "0", "1", "-1", "+5", " 7", "7 ", "0x10", "010", "1e3", "9223372036854775807", "9223372036854775808",
        "-9223372036854775808", std::string("\xD9\xA1"), std::string("\xEF\xBC\x91"), "abc", std::string("\xC3\xA9"),
        std::string("\xF0\x9F\x98\x80"), "a b", "$$", "x$\\ty", "1.2.3", "1.10.0", "A", "a", std::string("\xC3\x9F"),
        "SS"
    };
}

std::vector<std::string> TrapScripts::bodies()
{
    std::vector<std::string> list;
    const std::vector<std::string> currentValues = values();

    for (const std::string& x : currentValues)
    {
        for (const std::string& y :
        {
            std::string("2"), std::string("0"), std::string("-1"), std::string("x"), std::string("9223372036854775807")
        })
        {
            for (const char* op : { "+", "-", "*", "/", "%" })
            {
                ::updraft::test::ListOps::append(
                    list,
                    {
                        ::updraft::test::TextOps::args(std::string("IntOp $A %1 %2 %3\nDetailPrint \"[$A]\""),
                                                       { quoted(x), op, quoted(y) })
                    });
            }
        }
    }

    for (const std::string& x : currentValues)
    {
        for (const std::string& y : currentValues)
        {
            ::updraft::test::ListOps::append(
                list,
                {
                    ::updraft::test::TextOps::args(
                      std::string("StrCmp %1 %2 eq ne\neq:\nDetailPrint \"eq\"\nGoto end\nne:\nDetailPrint \"ne\"\nend:"),
                      { quoted(x), quoted(y) })
                });

            std::string ifs;

            for (const char* op : { "==", "!=", "<", "<=", ">", ">=", "V==", "V<", "V>=" })
            {
                ifs += ::updraft::test::TextOps::args(
                    std::string(
                        "StrCpy $A %1\nStrCpy $B %2\n${If} $A %3 $B\nDetailPrint \"%3 yes\"\n${Else}\nDetailPrint \"%3 no\"\n${EndIf}\n"),
                    { quoted(x), quoted(y), std::string_view(op) });
            }

            ::updraft::test::ListOps::append(list, { ifs });
        }
    }

    for (const std::string& x :
    {
        std::string("1"), std::string("3"), std::string("-2"), std::string(" 2"), std::string("x"), std::string("0x2")
    })
    {
        for (const std::string& y :
             { std::string("3"), std::string("1"), std::string("0"), std::string("y"), std::string("2 ") })
        {
            ::updraft::test::ListOps::append(
                list,
                {
                    ::updraft::test::TextOps::args(
                      std::string(
                          "StrCpy $C 0\n${ForEach} $A %1 %2\nIntOp $C $C + 1\n${If} $C > 5\nGoto out\n${EndIf}\nDetailPrint \"$A\"\n${EndForEach}\nout:\nDetailPrint \"done $C\""),
                      { quoted(x), quoted(y) })
                });
        }
    }

    ::updraft::test::ListOps::append(
        list,
        {
            "StrCpy $A \"v\u00e9\"\nDetailPrint \"$a ${A} $Ab $$INSTDIR $INSTALL_MODE ${NAME} $VERSION $PRODUCT\"",
            "StrCpy $A \"$INSTDIR\"\nStrCpy $B \"$A/$A\"\nDetailPrint \"$B\"\nDetailPrint \"$\\r$\\n$\\t$\\\"$\\'$\\`\""
        });

    for (const std::string& x : currentValues)
    {
        ::updraft::test::ListOps::append(
            list,
            {
                ::updraft::base::Text::qtArg(
                  std::string(
                      "FileWrite \"$INSTDIR/t.txt\" %1\nFileWrite \"$INSTDIR/t.txt\" %1 /append\nFileReplace \"$INSTDIR/t.txt\" %1 \"<$\\r$\\n>\""),
                  quoted(x))
            });
        ::updraft::test::ListOps::append(
            list,
            {
                ::updraft::base::Text::qtArg(
                  std::string(
                      "WriteINIStr \"$INSTDIR/a.ini\" %1 %1 %1\nWriteINIStr \"$INSTDIR/a.ini\" \"S\" \"k\" %1\nReadINIStr $A \"$INSTDIR/a.ini\" \"s\" \"K\"\n"
                      "ReadINIStr $B \"$INSTDIR/a.ini\" %1 %1\nDetailPrint \"[$A][$B][$LASTERROR]\"\nDeleteINIStr \"$INSTDIR/a.ini\" %1 %1"),
                  quoted(x))
            });
        ::updraft::test::ListOps::append(
            list,
            {
                ::updraft::test::TextOps::args(
                  std::string(
                      "JsonSet \"$INSTDIR/a.json\" \"a.b[0]\" %1\nJsonSet \"$INSTDIR/a.json\" \"n\" \"json:%2\"\nJsonGet $A \"$INSTDIR/a.json\" \"a.b[0]\"\n"
                      "JsonGet $B \"$INSTDIR/a.json\" \"n\"\nDetailPrint \"[$A][$B][$LASTERROR]\""),
                  { quoted(x), x })
            });
        ::updraft::test::ListOps::append(
            list,
            {
                ::updraft::base::Text::qtArg(
                  std::string(
                      "SetOutPath \"$INSTDIR/%1\"\nFileWrite \"x.txt\" \"1\"\nCreateDirectory \"$OUTDIR/d%1\"\nRename \"$OUTDIR/x.txt\" \"$OUTDIR/X%1.txt\"\n"
                      "CopyFiles \"$OUTDIR/X%1.txt\" \"$INSTDIR/copy\"\nIfFileExists \"$INSTDIR/copy/X%1.txt\" yes no\nyes:\nDetailPrint \"yes\"\nno:\nDelete \"$OUTDIR/X%1.txt\""),
                  x)
            });
    }

    for (const std::string& m :
    {
        std::string("755"), std::string("0644"), std::string("4755"), std::string("u+x"), std::string("999"),
        std::string(""), std::string("7777")
    })
    {
        ::updraft::test::ListOps::append(
            list,
            {
                ::updraft::base::Text::qtArg(
                  std::string(
                      "FileWrite \"$INSTDIR/m\" \"x\"\nChmod \"$INSTDIR/m\" \"%1\"\nSymlink \"m\" \"$INSTDIR/l\"\nRMDir /r \"$INSTDIR/nope\""),
                  m)
            });
    }

    ::updraft::test::ListOps::append(
        list,
        {
            "MessageBox MB_YESNO \"q\" /SD IDNO IDYES y IDNO n\ny:\nDetailPrint \"y\"\nn:\nDetailPrint \"n\"",
            "EnvSet user \"A_B\" \"$INSTDIR\"\nEnvPathAppend user \"$INSTDIR/bin\"\nEnvPathPrepend user \"$INSTDIR/sbin\"\nEnvPathRemove user \"$INSTDIR/bin\""
        });
    return list;
}
