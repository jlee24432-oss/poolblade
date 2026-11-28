// Four numbers at a time. Intel's SSE2 as it is; on ARM (Apple Silicon) the same names through sse2neon.h, a single
// MIT-licensed header that has to be fetched into deps/sse2neon first (docs/MAC_PORT_PLAN.md).
#pragma once
#if defined(__aarch64__) || defined(_M_ARM64)
    #include <sse2neon.h>
#else
    #include <emmintrin.h>
#endif
