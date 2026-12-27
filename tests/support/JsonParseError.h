// +--------------------------------------------------------------------------------------------------+
// | File:        JsonParseError.h                                                                    |
// | Description: Why a JSON text did not parse and where, in the shape of QJsonParseError.           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <string>

namespace updraft::test
{

class JsonParseError
{
public:
    enum ParseError
    {
        NoError = 0,
        UnterminatedObject,
        MissingNameSeparator,
        UnterminatedArray,
        IllegalValue,
        GarbageAtEnd
    };

    ParseError error = NoError;
    int offset = 0;
    std::string message;

    std::string errorString() const { return error == NoError ? "no error occurred" : message; }
};

} // namespace updraft::test
