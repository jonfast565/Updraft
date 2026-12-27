// +--------------------------------------------------------------------------------------------------+
// | File:        InternetConfig.h                                                                    |
// | Description: Internet Config, from its programmer's documentation; Retro68 has no header for it. |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <string>
#include <cstdio>
#include <Files.h>

namespace updraft::macos9
{

// Internet Config, from its programmer's documentation; Retro68 has no header for it.
class InternetConfig
{
public:
    InternetConfig();

    ~InternetConfig()
    {
        if (m_instance)
        {
            stop(m_instance);
        }
    }

    InternetConfig(const InternetConfig&) = delete;
    InternetConfig& operator=(const InternetConfig&) = delete;

    std::string value(const char* key) const; // as the bytes are; "" = not set

private:
    pascal long (*start)(void** instance, OSType creator) = nullptr;
    pascal long (*stop)(void* instance) = nullptr;
    pascal long (*get)(void* instance, const unsigned char* key, unsigned long* attributes, void* to,
                       long* size) = nullptr;
    void* m_instance = nullptr;
};

} // namespace updraft::macos9
