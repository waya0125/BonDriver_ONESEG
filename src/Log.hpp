// SPDX-License-Identifier: MIT
// Copyright (c) 2026 waya0125
#pragma once

#ifdef _WIN32
#include <windows.h>

#include <cstdarg>
#include <cstdio>

namespace oneseg {

// DebugView などで見るためのデバッグ出力（"[BonDriver_ONESEG] ..."）
inline void Log(const char* fmt, ...) {
    char buf[512];
    int n = std::snprintf(buf, sizeof(buf), "[BonDriver_ONESEG] ");
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(buf + n, sizeof(buf) - n, fmt, ap);
    va_end(ap);
    OutputDebugStringA(buf);
}

} // namespace oneseg
#endif
