#pragma once
#include "updraft/uds_lang/Export.h"
#include <QList>
#include <QString>

namespace updraft::uds {

struct UPDRAFT_UDS_LANG_EXPORT Token {
    QString text;        // quotes removed, escapes ($\n ...) left for interpolation
    bool startsQuoted = false;
    int col = 1;         // 1-based, within the logical line
};

// Splits one logical line (comments already removed) into words. A quote character opens a
// quoted segment at the start of a word or right after '='; quoted segments may be concatenated
// with adjacent text. Inside quotes `$\"` does not terminate the string. Sets *error on an
// unterminated quote.
UPDRAFT_UDS_LANG_EXPORT QList<Token> tokenize(const QString &line, QString *error = nullptr);

// Removes ; # and /* */ comments (outside quotes, comment markers only at word start) from one
// physical line. `inBlock` carries /* */ state across lines.
UPDRAFT_UDS_LANG_EXPORT QString stripComments(const QString &line, bool *inBlock);

// True when the (comment-stripped) line ends with a continuation backslash outside quotes.
UPDRAFT_UDS_LANG_EXPORT bool endsWithContinuation(const QString &line);

} // namespace updraft::uds
