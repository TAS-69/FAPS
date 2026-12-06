#pragma once

namespace ml::Log
{

    void Write(const char* level, const char* fmt, ...);
}

#define LOG(...)     ::ml::Log::Write("info ", __VA_ARGS__)
#define LOG_OK(...)  ::ml::Log::Write("ok   ", __VA_ARGS__)
#define LOG_ERR(...) ::ml::Log::Write("error", __VA_ARGS__)
// Developer diagnostics: in dev builds only, left out of release builds altogether.
#ifdef FAPS_RELEASE
#define DEV_LOG(...) ((void)0)
#else
#define DEV_LOG(...) ::ml::Log::Write("info ", __VA_ARGS__)
#endif
