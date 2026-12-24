// Flush-to-zero / denormals-are-zero for the audio thread. Reverb and delay tails decay into
// denormal range, where arithmetic is 10-100 times slower.
#pragma once
#if defined(__SSE__) || defined(_M_X64) || (defined(_M_IX86_FP) && _M_IX86_FP >= 1)
  #include <xmmintrin.h>
  #define GX_DENORM_SSE 1
#elif defined(_M_ARM64)
  #include <float.h>
#endif

namespace gx {

class ScopedNoDenormals {
 public:
  ScopedNoDenormals() noexcept {
#if defined(GX_DENORM_SSE)
    old_ = _mm_getcsr();
    _mm_setcsr(old_ | 0x8040u);   // FTZ | DAZ
#elif defined(__aarch64__)
    unsigned long long v;
    __asm__ __volatile__("mrs %0, fpcr" : "=r"(v));
    old_ = v;
    v |= (1ull << 24);            // FZ
    __asm__ __volatile__("msr fpcr, %0" : : "r"(v));
#elif defined(_M_ARM64)
    _controlfp_s(&old_, 0, 0);
    unsigned int unused;
    _controlfp_s(&unused, _DN_FLUSH, _MCW_DN);
#endif
  }
  ~ScopedNoDenormals() noexcept {
#if defined(GX_DENORM_SSE)
    _mm_setcsr(old_);
#elif defined(__aarch64__)
    unsigned long long v = old_;
    __asm__ __volatile__("msr fpcr, %0" : : "r"(v));
#elif defined(_M_ARM64)
    unsigned int unused;
    _controlfp_s(&unused, old_, _MCW_DN);
#endif
  }
  ScopedNoDenormals(const ScopedNoDenormals&) = delete;
  ScopedNoDenormals& operator=(const ScopedNoDenormals&) = delete;

 private:
#if defined(__aarch64__)
  unsigned long long old_ = 0;
#else
  unsigned int old_ = 0;
#endif
};

}  // namespace gx
