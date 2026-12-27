#include <cfloat>
#include <cmath>

#if defined(GEKKO)
// Replaces the C library's sqrtf everywhere. The Wii has no square root instruction
// and the library works the result out bit by bit. This starts from the processor's
// estimate of 1/sqrt (good to 1 part in 4096) and refines it in double precision.
// Rounded to float, that is the correct result for every number, as the library's is.
// It stays a function of its own: with the branches inlined, GCC would combine other
// multiplications and additions around it, and round the physics differently.
extern "C" float sqrtf(float v)
{
    if(!(v > 0.0f && v <= FLT_MAX))
        return v < 0.0f ? NAN : v;
    const double x = v, half = 0.5 * x;
    double y;
    __asm__("frsqrte %0,%1" : "=f"(y) : "f"(x));
    y += y * (0.5 - half * y * y);
    y += y * (0.5 - half * y * y);
    y += y * (0.5 - half * y * y);
    const double root = x * y;
    return static_cast<float>(root + 0.5 * y * (x - root * root));
}
#endif
