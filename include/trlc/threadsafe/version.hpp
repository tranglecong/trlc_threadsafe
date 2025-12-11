#pragma once

// Version information
#define TRLC_THREADSAFE_VERSION_MAJOR 2
#define TRLC_THREADSAFE_VERSION_MINOR 0
#define TRLC_THREADSAFE_VERSION_PATCH 0

#define TRLC_THREADSAFE_VERSION                                                    \
    (TRLC_THREADSAFE_VERSION_MAJOR * 10000 + TRLC_THREADSAFE_VERSION_MINOR * 100 + \
     TRLC_THREADSAFE_VERSION_PATCH)

#define TRLC_THREADSAFE_VERSION_STRING "2.0.0"

namespace trlc::threadsafe
{

constexpr int versionMajor()
{
    return TRLC_THREADSAFE_VERSION_MAJOR;
}

constexpr int versionMinor()
{
    return TRLC_THREADSAFE_VERSION_MINOR;
}

constexpr int versionPatch()
{
    return TRLC_THREADSAFE_VERSION_PATCH;
}

constexpr const char* versionString()
{
    return TRLC_THREADSAFE_VERSION_STRING;
}

}  // namespace trlc::threadsafe
