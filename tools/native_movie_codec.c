/* Host-side acceleration of the existing, byte-exact P3V v3 encoder. */
#include <stddef.h>
#include <stdint.h>
#ifdef _WIN32
#define API __declspec(dllexport)
#else
#define API
#endif

API void pal3_quantize(const uint8_t *source, uint8_t *target, size_t count)
{
    size_t i;
    for (i = 0; i < count; ++i) {
        uint16_t p = (uint16_t)(source[2 * i] | (source[2 * i + 1] << 8));
        target[i] = (uint8_t)(((p >> 13) << 5) |
                             (((p >> 8) & 7) << 2) | ((p >> 3) & 3));
    }
}

API size_t pal3_delta(const uint8_t *frame, const uint8_t *previous,
                      size_t count, uint8_t *output)
{
    size_t i = 0, used = 0;
    while (i < count) {
        size_t run;
        if (frame[i] == previous[i]) {
            run = 1;
            while (run < 128 && i + run < count &&
                   frame[i + run] == previous[i + run])
                ++run;
            output[used++] = (uint8_t)(run - 1);
            i += run;
            continue;
        }
        run = 1;
        while (run < 64 && i + run < count && frame[i + run] == frame[i])
            ++run;
        if (run >= 2) {
            output[used++] = (uint8_t)(0xc0 | (run - 1));
            output[used++] = frame[i];
            i += run;
            continue;
        }
        {
            size_t start = i++, p;
            while (i < count && i - start < 64) {
                if (frame[i] == previous[i])
                    break;
                if (i + 1 < count && frame[i + 1] == frame[i])
                    break;
                ++i;
            }
            output[used++] = (uint8_t)(0x80 | (i - start - 1));
            for (p = start; p < i; ++p)
                output[used++] = frame[p];
        }
    }
    return used;
}
