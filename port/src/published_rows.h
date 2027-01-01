// The parts of USER's picture for the host that changed since the host took it, one span for each row. Written where
// the picture is, read by a front end that puts only them on the screen (tools/neo98_console.cpp).
#pragma once
#include <cstring>
#ifdef __SSE2__
#include <emmintrin.h>
#endif
namespace PublishedRows
{
constexpr int Rows = 2048, Columns = 1 << 20;
inline int left[Rows], right[Rows]; // right <= left: nothing
inline void Touch(int l, int t, int r, int b)
{
    for (int y = t < 0 ? 0 : t; y < b && y < Rows; ++y)
    {
        if (right[y] <= left[y]) { left[y] = l < 0 ? 0 : l; right[y] = r; continue; }
        if (l < left[y]) left[y] = l < 0 ? 0 : l;
        if (r > right[y]) right[y] = r;
    }
}
inline void All() { Touch(0, 0, Columns, Rows); }
inline void Clear() { memset(left, 0, sizeof left); memset(right, 0, sizeof right); }
// 16 pixels
inline bool Same(const unsigned char *a, const unsigned char *b)
{
#ifdef __SSE2__
    const auto different = [&](int k) { return _mm_xor_si128(_mm_loadu_si128(reinterpret_cast<const __m128i *>(a + k)),
                                                             _mm_loadu_si128(reinterpret_cast<const __m128i *>(b + k))); };
    const __m128i any = _mm_or_si128(_mm_or_si128(different(0), different(16)), _mm_or_si128(different(32), different(48)));
    return _mm_movemask_epi8(_mm_cmpeq_epi8(any, _mm_setzero_si128())) == 0xffff;
#else
    return !memcmp(a, b, 64);
#endif
}
// Copies a picture with 32 bits per pixel onto the one before, only where they differ, and notes it.
inline void Copy(unsigned char *to, const unsigned char *from, int width, int height)
{
    const int stride = width * 4, blocks = stride / 64;
    for (int y = 0; y < height; ++y, to += stride, from += stride)
    {
        int first = 0, last = blocks;
        while (first < last && Same(to + first * 64, from + first * 64)) ++first;
        const bool tail = stride > blocks * 64 && memcmp(to + blocks * 64, from + blocks * 64, size_t(stride - blocks * 64));
        if (!tail) while (last > first && Same(to + last * 64 - 64, from + last * 64 - 64)) --last;
        const int end = tail ? stride : last * 64;
        if (first * 64 >= end) continue;
        memcpy(to + first * 64, from + first * 64, size_t(end - first * 64));
        Touch(first * 16, y, end / 4, y + 1);
    }
}
}
