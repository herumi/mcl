#pragma once

#ifdef _WIN32
#include <intrin.h>
#else
#include <x86intrin.h>
#endif

#if defined(__GNUC__)
	#pragma GCC diagnostic push
	#pragma GCC diagnostic ignored "-Wunused-function"
#endif

typedef __m512i Vec;
typedef __mmask8 Vmask;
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
	return _mm512_setzero_epi32();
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
	return _mm512_set1_epi32(1);
}

// low(c+a*b)
// vpmadd52luq
inline Vec vmulL(const Vec& a, const Vec& b, const Vec& c = vzero())
{
	return _mm512_madd52lo_epu64(c, a, b);
}

// high(c+a*b)
// vpmadd52huq
inline Vec vmulH(const Vec& a, const Vec& b, const Vec& c = vzero())
{
	return _mm512_madd52hi_epu64(c, a, b);
}

inline Vec vpaddq(const Vec& a, const Vec& b)
{
	return _mm512_add_epi64(a, b);
}

inline Vec vpaddq(const Vmask& v, const Vec& a, const Vec& b)
{
	return _mm512_mask_add_epi64(a, v, a, b);
}

inline Vec vpsubq(const Vec& a, const Vec& b)
{
	return _mm512_sub_epi64(a, b);
}

inline Vec vpsubq(const Vmask& v, const Vec& a, const Vec& b)
{
	return _mm512_mask_sub_epi64(a, v, a, b);
}

inline Vec vpsrlq(const Vec& a, size_t b)
{
	return _mm512_srli_epi64(a, int(b));
}

inline Vec vpsllq(const Vec& a, size_t b)
{
	return _mm512_slli_epi64(a, int(b));
}

inline Vec vpandq(const Vec& a, const Vec& b)
{
	return _mm512_and_epi64(a, b);
}

// return !a & b
inline Vec vpandnq(const Vec& a, const Vec& b)
{
	return _mm512_andnot_epi64(a, b);
}

inline Vec vporq(const Vec& a, const Vec& b)
{
	return _mm512_or_epi64(a, b);
}

inline Vec vpxorq(const Vec& a, const Vec& b)
{
	return _mm512_xor_epi64(a, b);
}

inline Vec vpunpcklqdq(const Vec& a, const Vec& b)
{
	return _mm512_unpacklo_epi64(a, b);
}

inline Vec vpunpckhqdq(const Vec& a, const Vec& b)
{
	return _mm512_unpackhi_epi64(a, b);
}

template<uint8_t imm>
inline Vec vshuffi64x2(const Vec& a, const Vec& b)
{
	return _mm512_shuffle_i64x2(a, b, imm);
}

//template<int scale=8>
inline Vec vpgatherqq(const Vec& idx, const void *base)
{
#if 0
	const Unit *p = (const Unit *)&idx;
	const Unit *src = (const Unit *)base;
	Vec v;
	Unit *q = (Unit *)&v;
	for (size_t i = 0; i < M; i++) {
		q[i] = src[idx[i]];
	}
	return v;
#else
	const int scale = 8;
	return _mm512_i64gather_epi64(idx, base, scale);
#endif
}

inline Vec vmovdqu64(const void *base)
{
	return _mm512_loadu_epi64(base);
}

inline Vec vmovdqu64(const Vmask& v, const void *base)
{
	return _mm512_maskz_loadu_epi64(v, base);
}

inline void vmovdqu64(void *base, const Vec& v)
{
	_mm512_storeu_epi64(base, v);
}

// store the lanes of k
inline void vmovdqu64(void *base, const Vmask& k, const Vec& v)
{
	_mm512_mask_storeu_epi64(base, k, v);
}

// base must be 64-byte aligned
inline Vec vmovdqa64(const void *base)
{
	return _mm512_load_epi64(base);
}

inline void vmovdqa64(void *base, const Vec& v)
{
	_mm512_store_epi64(base, v);
}

inline void vpscatterqq(void *base, const Vec& idx, const Vec& v)
{
	const int scale = 8;
	_mm512_i64scatter_epi64(base, idx, v, scale);
}

// return [H:L][idx]
inline Vec vperm2tq(const Vec& L, const Vec& idx, const Vec& H)
{
	return _mm512_permutex2var_epi64(L, idx, H);
}

inline Vmask vpcmpeqq(const Vec& a, const Vec& b)
{
	return _mm512_cmpeq_epi64_mask(a, b);
}

inline Vmask vpcmpneqq(const Vec& a, const Vec& b)
{
	return _mm512_cmpneq_epi64_mask(a, b);
}

inline Vmask vpcmpgtq(const Vec& a, const Vec& b)
{
	return _mm512_cmpgt_epi64_mask(a, b);
}

inline Vmask kandb(const Vmask& a, const Vmask& b)
{
	return (Vmask)_mm512_kand(a, b);
}

inline Vmask korb(const Vmask& a, const Vmask& b)
{
	return (Vmask)_mm512_kor(a, b);
}

// return !a & b
inline Vmask kandnb(const Vmask& a, const Vmask& b)
{
	return (Vmask)_mm512_kandn(a, b);
}

inline Vmask knotb(const Vmask& a)
{
	return (Vmask)_mm512_knot(a);
}

inline Vmask kxorb(const Vmask& a, const Vmask& b)
{
	return (Vmask)_mm512_kxor(a, b);
}

inline Vec vpbroadcastq(int64_t a)
{
	return _mm512_set1_epi64(a);
}

// return c ? a&b : d;
inline Vec vpandq(const Vmask& c, const Vec& a, const Vec& b, const Vec& d)
{
	return _mm512_mask_and_epi64(d, c, a, b);
}

// return c ? a : b;
inline Vec vselect(const Vmask& c, const Vec& a, const Vec& b)
{
	return vpandq(c, a, a, b);
}

template<uint8_t imm>
inline Vec vpternlogq(const Vec& a, const Vec& b, const Vec& c)
{
	return _mm512_ternarylogic_epi64(a, b, c, imm);
}

// the bit i of the result is 1 if the lane i of v is set
inline uint32_t maskToBits(const Vmask& v)
{
	return uint32_t(v);
}

// the lane i of the result is set if the bit i of bits is 1
inline Vmask bitsToMask(uint32_t bits)
{
	return Vmask(bits);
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

/*
inline VecA vpbroadcastq(int64_t a)
{
	return _mm512_set1_epi64(a);
}
*/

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

#if defined(__GNUC__)
	#pragma GCC diagnostic pop
#endif
