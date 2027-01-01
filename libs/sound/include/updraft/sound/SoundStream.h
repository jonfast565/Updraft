// +--------------------------------------------------------------------------------------------------+
// | File:        SoundStream.h                                                                       |
// | Description: A device at work.                                                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once

namespace updraft::sound
{

// A device at work. It stops when this is destroyed, and calls nobody afterwards.
class SoundStream
{
public:
    SoundStream() = default;
    virtual ~SoundStream() = default;
    SoundStream(const SoundStream&) = delete;
    SoundStream& operator=(const SoundStream&) = delete;
};

} // namespace updraft::sound
