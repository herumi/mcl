#pragma once
/*
	the 256-bit (AVX2 + AVX-IFMA, VEX) version of avx512.hpp
	the same function names and the same meanings as avx512.hpp in the namespace avx_ifma, 4 lanes instead of 8.
	the differences:
	- Vmask is not a k register but a vector whose lanes are 0 or -1 (all bits). the functions taking Vmask assume it
	- vshuffi64x2 has the meaning of the 256-bit instruction (see the comment of the function)
	- vperm2tq uses the lower 3 bits of idx (2 bits for the position and 1 bit for L / H)
	- vpscatterqq, vperm2tq and vpternlogq are emulated (no such instructions in AVX2)
	the file must be compiled with AVX2 and AVX-IFMA enabled (e.g. target("avx2,avxifma") of clang / gcc)
*/

#ifdef _WIN32
#include <intrin.h>
#else
#include <x86intrin.h>
#endif
#include <immintrin.h>
#include <stdint.h>
#include <stddef.h>

#if defined(__GNUC__)
	#pragma GCC diagnostic push
	#pragma GCC diagnostic ignored "-Wunused-function"
#endif

namespace avx_ifma {

typedef __m256i Vec;
// each lane is 0 or -1
struct Vmask {
	__m256i v;
	Vmask() {}
	explicit Vmask(const __m256i& v) : v(v) {}
	// true if some lane is set (the same as the conversion of __mmask8 of avx512.hpp to bool)
	explicit operator bool() const { return !_mm256_testz_si256(v, v); }
};
static const size_t vN = 2; // fixed
struct VecA {
	Vec v[vN];
	VecA& operator=(const Vec& x)
	{
		v[0] = x;
		v[1] = x;
		return *this;
	}
	VecA() {}
	VecA(const Vec& x) { v[0] = x; v[1] = x; }
};

struct VmaskA {
	Vmask v[vN];
};

// prefetch the cache line of p into all the cache levels
inline void prefetchT0(const void *p)
{
	_mm_prefetch((const char*)p, _MM_HINT_T0);
}

template<class V=Vec>
inline V vzero()
{
	return _mm256_setzero_si256();
}

template<>
inline VecA vzero()
{
	VecA r;
	for (size_t i = 0; i < vN; i++) r.v[i] = vzero();
	return r;
}

inline Vec vone()
{
	return _mm256_set1_epi32(1);
}

// low(c+a*b)
// vpmadd52luq
inline Vec vmulL(const Vec& a, const Vec& b, const Vec& c = vzero())
{
	return _mm256_madd52lo_avx_epu64(c, a, b);
}

// high(c+a*b)
// vpmadd52huq
inline Vec vmulH(const Vec& a, const Vec& b, const Vec& c = vzero())
{
	return _mm256_madd52hi_avx_epu64(c, a, b);
}

inline Vec vpaddq(const Vec& a, const Vec& b)
{
	return _mm256_add_epi64(a, b);
}

// v ? a + b : a
inline Vec vpaddq(const Vmask& v, const Vec& a, const Vec& b)
{
	return _mm256_add_epi64(a, _mm256_and_si256(v.v, b));
}

inline Vec vpsubq(const Vec& a, const Vec& b)
{
	return _mm256_sub_epi64(a, b);
}

// v ? a - b : a
inline Vec vpsubq(const Vmask& v, const Vec& a, const Vec& b)
{
	return _mm256_sub_epi64(a, _mm256_and_si256(v.v, b));
}

inline Vec vpsrlq(const Vec& a, size_t b)
{
	return _mm256_srli_epi64(a, int(b));
}

inline Vec vpsllq(const Vec& a, size_t b)
{
	return _mm256_slli_epi64(a, int(b));
}

inline Vec vpandq(const Vec& a, const Vec& b)
{
	return _mm256_and_si256(a, b);
}

// return !a & b
inline Vec vpandnq(const Vec& a, const Vec& b)
{
	return _mm256_andnot_si256(a, b);
}

inline Vec vporq(const Vec& a, const Vec& b)
{
	return _mm256_or_si256(a, b);
}

inline Vec vpxorq(const Vec& a, const Vec& b)
{
	return _mm256_xor_si256(a, b);
}

inline Vec vpunpcklqdq(const Vec& a, const Vec& b)
{
	return _mm256_unpacklo_epi64(a, b);
}

inline Vec vpunpckhqdq(const Vec& a, const Vec& b)
{
	return _mm256_unpackhi_epi64(a, b);
}

/*
	the same as vshufi64x2 of ymm (AVX-512VL)
	the lower 128 bits = the (imm & 1)-th 128 bits of a
	the upper 128 bits = the ((imm >> 1) & 1)-th 128 bits of b
*/
template<uint8_t imm>
inline Vec vshuffi64x2(const Vec& a, const Vec& b)
{
	return _mm256_permute2x128_si256(a, b, (imm & 1) | ((2 | ((imm >> 1) & 1)) << 4));
}

//template<int scale=8>
inline Vec vpgatherqq(const Vec& idx, const void *base)
{
	const int scale = 8;
	return _mm256_i64gather_epi64((const long long*)base, idx, scale);
}

inline Vec vmovdqu64(const void *base)
{
	return _mm256_loadu_si256((const __m256i*)base);
}

// the lanes not in v are zero and not accessed
inline Vec vmovdqu64(const Vmask& v, const void *base)
{
	return _mm256_maskload_epi64((const long long*)base, v.v);
}

inline void vmovdqu64(void *base, const Vec& v)
{
	_mm256_storeu_si256((__m256i*)base, v);
}

// store the lanes of k
inline void vmovdqu64(void *base, const Vmask& k, const Vec& v)
{
	_mm256_maskstore_epi64((long long*)base, k.v, v);
}

// base must be 32-byte aligned
inline Vec vmovdqa64(const void *base)
{
	return _mm256_load_si256((const __m256i*)base);
}

inline void vmovdqa64(void *base, const Vec& v)
{
	_mm256_store_si256((__m256i*)base, v);
}

// no scatter in AVX2
inline void vpscatterqq(void *base, const Vec& idx, const Vec& v)
{
	uint64_t *p = (uint64_t*)base;
#if 1
	// pextrq r64, xmm, 1 after vextracti128 is cheaper than store and reload
	const __m128i iL = _mm256_castsi256_si128(idx);
	const __m128i iH = _mm256_extracti128_si256(idx, 1);
	const __m128i vL = _mm256_castsi256_si128(v);
	const __m128i vH = _mm256_extracti128_si256(v, 1);
	p[_mm_cvtsi128_si64(iL)] = _mm_cvtsi128_si64(vL);
	p[_mm_extract_epi64(iL, 1)] = _mm_extract_epi64(vL, 1);
	p[_mm_cvtsi128_si64(iH)] = _mm_cvtsi128_si64(vH);
	p[_mm_extract_epi64(iH, 1)] = _mm_extract_epi64(vH, 1);
#else
	uint64_t i[4], x[4];
	_mm256_storeu_si256((__m256i*)i, idx);
	_mm256_storeu_si256((__m256i*)x, v);
	for (size_t j = 0; j < 4; j++) p[i[j]] = x[j];
#endif
}

// return [H:L][idx] ; idx & 3 is the position and idx & 4 selects H
inline Vec vperm2tq(const Vec& L, const Vec& idx, const Vec& H)
{
	// AVX2 has no variable permutation of 64-bit lanes, so use that of 32-bit lanes (2i, 2i+1)
	const Vec pos = _mm256_slli_epi64(_mm256_and_si256(idx, _mm256_set1_epi64x(3)), 1);
	const Vec idx32 = _mm256_or_si256(pos, _mm256_slli_epi64(_mm256_add_epi64(pos, _mm256_set1_epi64x(1)), 32));
	const Vec l = _mm256_permutevar8x32_epi32(L, idx32);
	const Vec h = _mm256_permutevar8x32_epi32(H, idx32);
	// bit 2 of idx to the sign bit
	const Vec sel = _mm256_slli_epi64(idx, 61);
	return _mm256_castpd_si256(_mm256_blendv_pd(_mm256_castsi256_pd(l), _mm256_castsi256_pd(h), _mm256_castsi256_pd(sel)));
}

inline Vmask vpcmpeqq(const Vec& a, const Vec& b)
{
	return Vmask(_mm256_cmpeq_epi64(a, b));
}

inline Vmask vpcmpneqq(const Vec& a, const Vec& b)
{
	return Vmask(_mm256_xor_si256(_mm256_cmpeq_epi64(a, b), _mm256_set1_epi64x(-1)));
}

// signed (the same as avx512.hpp)
inline Vmask vpcmpgtq(const Vec& a, const Vec& b)
{
	return Vmask(_mm256_cmpgt_epi64(a, b));
}

inline Vmask kandb(const Vmask& a, const Vmask& b)
{
	return Vmask(_mm256_and_si256(a.v, b.v));
}

inline Vmask korb(const Vmask& a, const Vmask& b)
{
	return Vmask(_mm256_or_si256(a.v, b.v));
}

// return !a & b
inline Vmask kandnb(const Vmask& a, const Vmask& b)
{
	return Vmask(_mm256_andnot_si256(a.v, b.v));
}

inline Vmask knotb(const Vmask& a)
{
	return Vmask(_mm256_xor_si256(a.v, _mm256_set1_epi64x(-1)));
}

inline Vmask kxorb(const Vmask& a, const Vmask& b)
{
	return Vmask(_mm256_xor_si256(a.v, b.v));
}

inline Vec vpbroadcastq(int64_t a)
{
	return _mm256_set1_epi64x(a);
}

// return c ? a : b;
inline Vec vselect(const Vmask& c, const Vec& a, const Vec& b)
{
	return _mm256_blendv_epi8(b, a, c.v);
}

// return c ? a&b : d;
inline Vec vpandq(const Vmask& c, const Vec& a, const Vec& b, const Vec& d)
{
	return vselect(c, _mm256_and_si256(a, b), d);
}

/*
	bit (a << 2 | b << 1 | c) of imm for each bit of a, b, c
	no vpternlogq in AVX2, so expand it to and / or / not
*/
template<uint8_t imm>
inline Vec vpternlogq(const Vec& a, const Vec& b, const Vec& c)
{
	if (imm == 0xA8) return _mm256_and_si256(_mm256_or_si256(a, b), c); // (a | b) & c
	if (imm == 0x96) return _mm256_xor_si256(_mm256_xor_si256(a, b), c); // a ^ b ^ c
	if (imm == 0xE8) return _mm256_or_si256(_mm256_and_si256(a, b), _mm256_and_si256(_mm256_or_si256(a, b), c)); // majority
	if (imm == 0xCA) return _mm256_or_si256(_mm256_and_si256(a, b), _mm256_andnot_si256(a, c)); // a ? b : c
	const Vec ones = _mm256_set1_epi64x(-1);
	Vec r = _mm256_setzero_si256();
	for (int i = 0; i < 8; i++) {
		if ((imm >> i) & 1) {
			Vec t = (i & 4) ? a : _mm256_xor_si256(a, ones);
			t = (i & 2) ? _mm256_and_si256(t, b) : _mm256_andnot_si256(b, t);
			t = (i & 1) ? _mm256_and_si256(t, c) : _mm256_andnot_si256(c, t);
			r = _mm256_or_si256(r, t);
		}
	}
	return r;
}

// the bit i of the result is 1 if the lane i of v is set
inline uint32_t maskToBits(const Vmask& v)
{
	return uint32_t(_mm256_movemask_pd(_mm256_castsi256_pd(v.v)));
}

// the lane i of the result is set if the bit i of bits is 1
inline Vmask bitsToMask(uint32_t bits)
{
	const __m256i b = _mm256_set_epi64x(8, 4, 2, 1);
	return Vmask(_mm256_cmpeq_epi64(_mm256_and_si256(_mm256_set1_epi64x(bits), b), b));
}

/////

inline VecA vmulL(const VecA& a, const VecA& b, const VecA& c)
{
	VecA r;
	for (size_t i = 0; i < vN; i++) r.v[i] = vmulL(a.v[i], b.v[i], c.v[i]);
	return r;
}

inline VecA vmulL(const VecA& a, const VecA& b, const Vec& c = vzero())
{
	VecA r;
	for (size_t i = 0; i < vN; i++) r.v[i] = vmulL(a.v[i], b.v[i], c);
	return r;
}

inline VecA vmulL(const Vec& a, const VecA& b, const VecA& c)
{
	VecA r;
	for (size_t i = 0; i < vN; i++) r.v[i] = vmulL(a, b.v[i], c.v[i]);
	return r;
}

inline VecA vmulL(const VecA& a, const Vec& b, const VecA& c)
{
	VecA r;
	for (size_t i = 0; i < vN; i++) r.v[i] = vmulL(a.v[i], b, c.v[i]);
	return r;
}

inline VecA vmulL(const VecA& a, const Vec& b)
{
	VecA r;
	for (size_t i = 0; i < vN; i++) r.v[i] = vmulL(a.v[i], b);
	return r;
}

inline VecA vmulH(const VecA& a, const VecA& b, const VecA& c)
{
	VecA r;
	for (size_t i = 0; i < vN; i++) r.v[i] = vmulH(a.v[i], b.v[i], c.v[i]);
	return r;
}

inline VecA vmulH(const VecA& a, const VecA& b, const Vec& c = vzero())
{
	VecA r;
	for (size_t i = 0; i < vN; i++) r.v[i] = vmulH(a.v[i], b.v[i], c);
	return r;
}

inline VecA vmulH(const Vec& a, const VecA& b)
{
	VecA r;
	for (size_t i = 0; i < vN; i++) r.v[i] = vmulH(a, b.v[i]);
	return r;
}

inline VecA vpaddq(const VecA& a, const VecA& b)
{
	VecA r;
	for (size_t i = 0; i < vN; i++) r.v[i] = vpaddq(a.v[i], b.v[i]);
	return r;
}

inline VecA vpaddq(const VecA& a, const Vec& b)
{
	VecA r;
	for (size_t i = 0; i < vN; i++) r.v[i] = vpaddq(a.v[i], b);
	return r;
}

inline VecA vpaddq(const VmaskA& v, const VecA& a, const VecA& b)
{
	VecA r;
	for (size_t i = 0; i < vN; i++) r.v[i] = vpaddq(v.v[i], a.v[i], b.v[i]);
	return r;
}

inline VecA vpaddq(const VmaskA& v, const VecA& a, const Vec& b)
{
	VecA r;
	for (size_t i = 0; i < vN; i++) r.v[i] = vpaddq(v.v[i], a.v[i], b);
	return r;
}

inline VecA vpsubq(const VecA& a, const VecA& b)
{
	VecA r;
	for (size_t i = 0; i < vN; i++) r.v[i] = vpsubq(a.v[i], b.v[i]);
	return r;
}

inline VecA vpsubq(const VecA& a, const Vec& b)
{
	VecA r;
	for (size_t i = 0; i < vN; i++) r.v[i] = vpsubq(a.v[i], b);
	return r;
}

inline VecA vpsubq(const Vec& a, const VecA& b)
{
	VecA r;
	for (size_t i = 0; i < vN; i++) r.v[i] = vpsubq(a, b.v[i]);
	return r;
}

inline VecA vpsubq(const VmaskA& v, const VecA& a, const VecA& b)
{
	VecA r;
	for (size_t i = 0; i < vN; i++) r.v[i] = vpsubq(v.v[i], a.v[i], b.v[i]);
	return r;
}

inline VecA vpsrlq(const VecA& a, size_t b)
{
	VecA r;
	for (size_t i = 0; i < vN; i++) r.v[i] = vpsrlq(a.v[i], b);
	return r;
}

inline VecA vpsllq(const VecA& a, size_t b)
{
	VecA r;
	for (size_t i = 0; i < vN; i++) r.v[i] = vpsllq(a.v[i], b);
	return r;
}

inline VecA vpandq(const VecA& a, const VecA& b)
{
	VecA r;
	for (size_t i = 0; i < vN; i++) r.v[i] = vpandq(a.v[i], b.v[i]);
	return r;
}

inline VecA vpandnq(const VecA& a, const VecA& b)
{
	VecA r;
	for (size_t i = 0; i < vN; i++) r.v[i] = vpandnq(a.v[i], b.v[i]);
	return r;
}

inline VecA vpandq(const VecA& a, const Vec& b)
{
	VecA r;
	for (size_t i = 0; i < vN; i++) r.v[i] = vpandq(a.v[i], b);
	return r;
}

inline VecA vporq(const VecA& a, const VecA& b)
{
	VecA r;
	for (size_t i = 0; i < vN; i++) r.v[i] = vporq(a.v[i], b.v[i]);
	return r;
}

inline VecA vpxorq(const VecA& a, const VecA& b)
{
	VecA r;
	for (size_t i = 0; i < vN; i++) r.v[i] = vpxorq(a.v[i], b.v[i]);
	return r;
}

//template<int scale=8>
inline VecA vpgatherqq(const VecA& idx, const void *base)
{
	VecA r;
	for (size_t i = 0; i < vN; i++) r.v[i] = vpgatherqq(idx.v[i], base);
	return r;
}

inline void vpscatterqq(void *base, const VecA& idx, const VecA& v)
{
	for (size_t i = 0; i < vN; i++) vpscatterqq(base, idx.v[i], v.v[i]);
}

// return [H:L][idx]
inline VecA vperm2tq(const VecA& L, const VecA& idx, const VecA& H)
{
	VecA r;
	for (size_t i = 0; i < vN; i++) r.v[i] = vperm2tq(L.v[i], idx.v[i], H.v[i]);
	return r;
}

inline VmaskA vpcmpeqq(const VecA& a, const VecA& b)
{
	VmaskA r;
	for (size_t i = 0; i < vN; i++) r.v[i] = vpcmpeqq(a.v[i], b.v[i]);
	return r;
}

inline VmaskA vpcmpeqq(const VecA& a, const Vec& b)
{
	VmaskA r;
	for (size_t i = 0; i < vN; i++) r.v[i] = vpcmpeqq(a.v[i], b);
	return r;
}

inline VmaskA vpcmpneqq(const VecA& a, const VecA& b)
{
	VmaskA r;
	for (size_t i = 0; i < vN; i++) r.v[i] = vpcmpneqq(a.v[i], b.v[i]);
	return r;
}

inline VmaskA vpcmpneqq(const VecA& a, const Vec& b)
{
	VmaskA r;
	for (size_t i = 0; i < vN; i++) r.v[i] = vpcmpneqq(a.v[i], b);
	return r;
}

inline VmaskA vpcmpgtq(const VecA& a, const VecA& b)
{
	VmaskA r;
	for (size_t i = 0; i < vN; i++) r.v[i] = vpcmpgtq(a.v[i], b.v[i]);
	return r;
}

inline VmaskA vpcmpgtq(const VecA& a, const Vec& b)
{
	VmaskA r;
	for (size_t i = 0; i < vN; i++) r.v[i] = vpcmpgtq(a.v[i], b);
	return r;
}
inline VmaskA kandb(const VmaskA& a, const VmaskA& b)
{
	VmaskA r;
	for (size_t i = 0; i < vN; i++) r.v[i] = kandb(a.v[i], b.v[i]);
	return r;
}

inline VmaskA korb(const VmaskA& a, const VmaskA& b)
{
	VmaskA r;
	for (size_t i = 0; i < vN; i++) r.v[i] = korb(a.v[i], b.v[i]);
	return r;
}

inline VmaskA kandnb(const VmaskA& a, const VmaskA& b)
{
	VmaskA r;
	for (size_t i = 0; i < vN; i++) r.v[i] = kandnb(a.v[i], b.v[i]);
	return r;
}

inline VmaskA kxorb(const VmaskA& a, const VmaskA& b)
{
	VmaskA r;
	for (size_t i = 0; i < vN; i++) r.v[i] = kxorb(a.v[i], b.v[i]);
	return r;
}

// return c ? a&b : d;
inline VecA vpandq(const VmaskA& c, const VecA& a, const VecA& b, const VecA& d)
{
	VecA r;
	for (size_t i = 0; i < vN; i++) r.v[i] = vpandq(c.v[i], a.v[i], b.v[i], d.v[i]);
	return r;
}

// return c ? a : b;
inline VecA vselect(const VmaskA& c, const VecA& a, const VecA& b)
{
	VecA r;
	for (size_t i = 0; i < vN; i++) r.v[i] = vselect(c.v[i], a.v[i], b.v[i]);
	return r;
}

// return c ? a : b;
inline VecA vselect(const VmaskA& c, const Vec& a, const Vec& b)
{
	VecA r;
	for (size_t i = 0; i < vN; i++) r.v[i] = vselect(c.v[i], a, b);
	return r;
}

template<uint8_t imm>
inline VecA vpternlogq(const VecA& a, const VecA& b, const VecA& c)
{
	VecA r;
	for (size_t i = 0; i < vN; i++) r.v[i] = vpternlogq<imm>(a.v[i], b.v[i], c.v[i]);
	return r;
}

template<uint8_t imm>
inline VecA vpternlogq(const VecA& a, const VecA& b, const Vec& c)
{
	VecA r;
	for (size_t i = 0; i < vN; i++) r.v[i] = vpternlogq<imm>(a.v[i], b.v[i], c);
	return r;
}

} // avx_ifma

#if defined(__GNUC__)
	#pragma GCC diagnostic pop
#endif
