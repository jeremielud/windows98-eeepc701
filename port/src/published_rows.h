// The parts of USER's picture for the host that changed since the host took it, one span for each row. Written where
// the picture is, read by a front end that puts only them on the screen (tools/neo98_console.cpp).
#pragma once
#include <cstring>
#include <vector>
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
// A picture with 16 bits per pixel, 5-6-5. Finding what changed in it needs a copy of it: the pixels are then only
// converted there. `foreign` marks the rows where something else, such as the pointer, was drawn since.
inline std::vector<unsigned char> sixteen;
inline int sixteen_width = 0, sixteen_height = 0;
inline unsigned char foreign[Rows];
inline void ForgetSixteen() { sixteen_width = sixteen_height = 0; }
inline void Foreign(int top, int bottom) { for (int y = top < 0 ? 0 : top; y < bottom && y < Rows; ++y) foreign[y] = 1; }
inline void Convert16(unsigned char *to, const unsigned char *from, int count)
{
    int i = 0;
#ifdef __SSE2__
    const __m128i five = _mm_set1_epi16(31), six = _mm_set1_epi16(63);
    for (; i + 8 <= count; i += 8)
    {
        const __m128i v = _mm_loadu_si128(reinterpret_cast<const __m128i *>(from + i * 2));
        const __m128i r = _mm_srli_epi16(v, 11), g = _mm_and_si128(_mm_srli_epi16(v, 5), six), b = _mm_and_si128(v, five);
        const __m128i red = _mm_or_si128(_mm_slli_epi16(r, 3), _mm_srli_epi16(r, 2));
        const __m128i green = _mm_or_si128(_mm_slli_epi16(g, 2), _mm_srli_epi16(g, 4));
        const __m128i low = _mm_or_si128(_mm_or_si128(_mm_slli_epi16(b, 3), _mm_srli_epi16(b, 2)), _mm_slli_epi16(green, 8));
        _mm_storeu_si128(reinterpret_cast<__m128i *>(to + i * 4), _mm_unpacklo_epi16(low, red));
        _mm_storeu_si128(reinterpret_cast<__m128i *>(to + i * 4 + 16), _mm_unpackhi_epi16(low, red));
    }
#endif
    for (; i < count; ++i)
    {
        const unsigned v = from[i * 2] | unsigned(from[i * 2 + 1]) << 8, r = v >> 11, g = v >> 5 & 63, b = v & 31;
        to[i * 4] = (unsigned char)(b << 3 | b >> 2);
        to[i * 4 + 1] = (unsigned char)(g << 2 | g >> 4);
        to[i * 4 + 2] = (unsigned char)(r << 3 | r >> 2);
        to[i * 4 + 3] = 0;
    }
}
inline void Copy16(unsigned char *to, const unsigned char *from, int from_stride, int width, int height)
{
    const int stride = width * 2, blocks = stride / 64;
    const bool whole = sixteen_width != width || sixteen_height != height;
    if (whole) { sixteen.assign(size_t(stride) * size_t(height), 0); sixteen_width = width; sixteen_height = height; }
    unsigned char *before = sixteen.data();
    for (int y = 0; y < height; ++y, to += width * 4, from += from_stride, before += stride)
    {
        int first = 0, end = stride;
        if (!whole && !(y < Rows && foreign[y]))
        {
            int last = blocks;
            while (first < last && Same(before + first * 64, from + first * 64)) ++first;
            const bool tail = stride > blocks * 64 && memcmp(before + blocks * 64, from + blocks * 64, size_t(stride - blocks * 64));
            if (!tail) { while (last > first && Same(before + last * 64 - 64, from + last * 64 - 64)) --last; end = last * 64; }
            first *= 64;
            if (first >= end) continue;
        }
        if (y < Rows) foreign[y] = 0;
        memcpy(before + first, from + first, size_t(end - first));
        Convert16(to + first * 2, from + first, (end - first) / 2);
        Touch(first / 2, y, end / 2, y + 1);
    }
}
}
