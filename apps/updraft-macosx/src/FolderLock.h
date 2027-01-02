// +--------------------------------------------------------------------------------------------------+
// | File:        FolderLock.h                                                                        |
// | Description: One client at a time in the client's folder.                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <string>

// One client at a time in the client's folder. The lock is let go when the program ends, however that happens.
class FolderLock
{
public:
    FolderLock(const std::string& folder, int patience); // tries for so many seconds
    ~FolderLock();

    FolderLock(const FolderLock&) = delete;
    FolderLock& operator=(const FolderLock&) = delete;

    explicit operator bool() const { return m_mine; }

    bool canWrite() const { return m_file >= 0; }

private:
    int m_file;
    bool m_mine = false;
};
