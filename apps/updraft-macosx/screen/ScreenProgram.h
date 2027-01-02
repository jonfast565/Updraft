// +--------------------------------------------------------------------------------------------------+
// | File:        ScreenProgram.h                                                                     |
// | Description: Updraft Screen: the client's helper in the session of whoever is signed in.         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once

namespace updraft::macosx
{

// Updraft Screen: the client's helper in the session of whoever is signed in. ScreenHelper starts it as
// "Updraft Screen UID", with its line and the memory for rows as files 3 and 4; it is of no use to anybody else.
class ScreenProgram
{
public:
    static int run(int count, char** words);

private:
    static bool becomes(int user); // root's rights are gone for good after this
};

} // namespace updraft::macosx
