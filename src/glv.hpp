#pragma once
#include <assert.h>
#include <string.h>
#include <new> // placement new of the per-thread work of mulVecCorePar
#ifndef MCL_GLV_ONLY_FUNC
#include "msm_slot.hpp" // the kept work buffers of mulVec (mallocLarge, MsmSlot)
#include "prime_tbl.hpp" // the id of the primes (the key of glv_param.hpp)
#endif
#ifdef _MSC_VER
	#include <intrin.h> // _mm_prefetch, __prefetch
#endif

namespace mcl {

template<class Ec> struct GLV1T;

namespace ec {

inline size_t ilog2(size_t n)
{
	if (n == 0) return 0;
	return cybozu::bsr(n) + 1;
}

// The number of ADD for n-elements with bucket size b
inline size_t glvCost(size_t n, size_t b)
{
	return (n + (size_t(1)<<(b+1))-1)/b;
}
// approximate value such that argmin { b: glvCost(n, b) }
inline size_t estimateBucketSize(size_t n)
{
	if (n <= 16) return 2;
	size_t log2n = ilog2(n);
	return log2n - ilog2(log2n);
}

/*
	First, get approximate value x and compute glvCost of x-1 and x+1,
	and return the minimum value.
*/
inline size_t glvGetTheoreticBucketSize(size_t n)
{
	size_t x = estimateBucketSize(n);
	size_t vm1 = x > 1 ? glvCost(n, x-1) : n;
	size_t v0 = glvCost(n, x);
	size_t vp1 = glvCost(n, x+1);
	if (vm1 <= v0) return x-1;
	if (vp1 < v0) return x+1;
	return x;
}

#ifndef MCL_MSM_MAX_TBL_BYTE
	// the max byte size of the bucket table 2^(b-1) * sizeof(G) of mulVecCore (the generic path): b <= 16 for G1 (144 bytes)
	// the cost model (not the cache) selects b <= 13 for n <= 2^18 split scalars and b = 16 for n >= 2^19 on Xeon w9-3495X, i9-13900H and Apple M4 Pro,
	// so the bound is loose for the generic path. The AVX-512 kernel passes its own bound (see getBucketSizeAffM in src/msm_avx.cpp).
	#define MCL_MSM_MAX_TBL_BYTE (size_t(8) << 20)
#endif
#ifndef MCL_MSM_REDUCE_MIN_B
	// use the batched bucket reduction (mulVecReduceTableBatch) if the number of the buckets of a window >= MCL_MSM_REDUCE_MIN_B
	// (the chains of the batch affine addition share one inversion per 2 M pairs, so the batch is slower for a small table:
	// 1.1-1.7x faster than the Jacobi running sums at B = 128, 1.2-2.2x at 256, 1.4-2.8x at 512 on Xeon w9-3495X, see memo 2026-11-05)
	#define MCL_MSM_REDUCE_MIN_B 128
#endif
#ifndef MCL_MSM_REDUCE_MAX_M
	// the max number of the chains of the batched bucket reduction (see msmReduceChainN)
	#define MCL_MSM_REDUCE_MAX_M 256
#endif

/*
	the number of the chains of the batched bucket reduction (mulVecReduceTableBatch) for B buckets (a power of 2):
	a larger M makes the Jacobi combination of the chains (about 2000 clk per chain) expensive
	and a smaller M makes the inversion shared by 2 M pairs expensive.
	the best M measured on Xeon w9-3495X (BLS12-381 / BN254, the AVX-512 kernel and the generic one, see memo 2026-11-05):
	16 for B <= 256, 32 for B = 512, B / 32 (in [32, MCL_MSM_REDUCE_MAX_M]) for B >= 1024, and the neighbors are within 5-15%
*/
inline size_t msmReduceChainN(size_t B)
{
	size_t M = B / 32;
	if (M < 32) M = (B >= 512) ? 32 : 16;
	if (M > MCL_MSM_REDUCE_MAX_M) M = MCL_MSM_REDUCE_MAX_M;
	return M;
}

/*
	cost model of the bucket method (mulVecCore) for n (split) scalars of maxBitSize bits with the window size b:
	the number of windows winN = ceil(maxBitSize / b), B = 2^(b-1) buckets (signed digits), and per window
	  (n - #nonempty buckets) bucket additions (cost 1 each) + B reductions (cost r each: sum += tbl[k], win += sum)
	  + a fixed cost c0 (doublings, the sort and the inversions of the batch affine addition, etc.)
	The weights are in units of 1/64 of a bucket addition and depend on the mode (the generic Jacobian addition,
	the batch affine addition, the SIMD kernel), not on the curve (the ratios of the field operations are the same).
	The expected number of nonempty buckets is B (1 - (1 - 1/B)^n).
	The batch affine addition reduces the buckets by the chains of the kernel (mulVecReduceTableBatch) if B >= MCL_MSM_REDUCE_MIN_B,
	which is cheaper than the Jacobi running sums: its cost is B r2 + M m2 (M = msmReduceChainN(B) chains, m2 = the fixed cost of a chain:
	the conversions to Jacobi and the Jacobi additions of the combination) instead of B r.
	The weights are fitted by misc/fit_msm.py (r, c0) and misc/fit_msm_reduce.py (r2, m2, c0 with r fixed)
	on the sweep of b by misc/msm_sweep.cpp (see memo 2026-11-04 and 2026-11-05).
*/
struct MsmCostParam {
	int32_t r;
	int32_t c0;
	int32_t r2; // the reduction of a bucket by the batched reduction (B >= MCL_MSM_REDUCE_MIN_B), r if 0
	int32_t m2; // the fixed cost of a chain of the batched reduction
};
inline uint64_t glvCostModel(size_t n, size_t b, size_t maxBitSize, const MsmCostParam& prm)
{
	const uint64_t winN = (maxBitSize + b - 1) / b;
	const uint64_t B = uint64_t(1) << (b - 1);
	const bool batchReduce = B >= MCL_MSM_REDUCE_MIN_B && prm.r2;
	const int32_t r = batchReduce ? prm.r2 : prm.r;
	const int64_t chainCost = batchReduce ? int64_t(msmReduceChainN(B)) * prm.m2 : 0;
	uint64_t adds;
	if (n >= 16 * B) {
		adds = n - B; // (1 - 1/B)^n < e^-16
	} else {
		// p = (1 - 1/B)^n in Q32 fixed point
		uint64_t base = (uint64_t(1) << 32) - ((uint64_t(1) << 32) / B);
		uint64_t p = uint64_t(1) << 32;
		for (size_t e = n; e > 0; e >>= 1) {
			if (e & 1) p = (p * base) >> 32;
			base = (base * base) >> 32;
		}
		const uint64_t nonempty = B - ((B * p) >> 32);
		adds = n - nonempty;
	}
	int64_t cost = int64_t(adds) * 64 + int64_t(B) * r + chainCost + prm.c0;
	if (cost < 0) cost = 0;
	return winN * uint64_t(cost);
}
/*
	argmin_b glvCostModel for b in [2, bMax] where 2^(bMax-1) * pointSize <= maxTblBytes (bMax <= 16)
	pointSize: sizeof(G) of the bucket table
*/
inline size_t glvGetBucketSizeByCost(size_t n, size_t maxBitSize, size_t pointSize, const MsmCostParam& prm, size_t maxTblBytes = MCL_MSM_MAX_TBL_BYTE)
{
	size_t bMax = 2;
	while (bMax < 16 && (size_t(1) << bMax) * pointSize <= maxTblBytes) bMax++;
	size_t best = 2;
	uint64_t bestCost = uint64_t(-1);
	for (size_t b = 2; b <= bMax; b++) {
		const uint64_t c = glvCostModel(n, b, maxBitSize, prm);
		if (c < bestCost) {
			bestCost = c;
			best = b;
		}
	}
	return best;
}
/*
	the weights fitted on Xeon w9-3495X (BLS12-381 and BN254 G1 together, n <= 2^19 split scalars, misc/fit_msm.py)
	and checked on i9-13900H and Apple M4 Pro: the model is within 6% of the measured best for n in [2^7, 2^18] (test/glv_test.cpp).
	r = 3.5 puts the crossing of b = 13 and b = 16 (cost(13) - cost(16) = 2n - 221184 (r - 1) for 128-bit scalars) between 2^18 and 2^19
	as measured on the three machines (b = 16 is 5-20% faster for n >= 2^19 and 7-8% slower at 2^18).
*/
// the generic Jacobian mixed addition: r = 3.5, c0 = -12.4 (no batched reduction)
inline const MsmCostParam& msmCostParamGeneric() { static const MsmCostParam prm = { 224, -791, 0, 0 }; return prm; }
/*
	the batch affine addition: r = 3.5, c0 = 12.2, r2 = 2.2, m2 = 5.7 (refitted on 2026-11-05 with the batched reduction, Xeon w9-3495X:
	the model is within 0.8% (BLS12-381) / 3.6% (BN254) of the measured best for n in [2^7, 2^19] split scalars, and selects b = 16 from 2^18)
*/
inline const MsmCostParam& msmCostParamBatch() { static const MsmCostParam prm = { 224, 781, 141, 367 }; return prm; }

#ifndef MCL_GLV_ONLY_FUNC

#ifndef MCL_MAX_N_TO_USE_STACK_FOR_MUL_VEC
	// use (1 << b) * sizeof(G) bytes stack + alpha if n <= MCL_MAX_N_TO_USE_STACK_FOR_MUL_VEC (otherwise malloc)
	// b = glvGetBucketSizeByCost(n, ...) <= 9 for n <= 1024: at most 72KiB (G1) or 144KiB (G2)
	// you can decrease this value but this algorithm is slow if n < 256
	#define MCL_MAX_N_TO_USE_STACK_FOR_MUL_VEC 1024
#endif
#ifndef MCL_MSM_MAX_STACK_TBL_BYTE
	// the max byte size of the bucket table (1 << b) * sizeof(G) on the stack
	// b of the cost model is at most 9 for n <= 1024 but b of the argument of mulVec may be large (b = 16: 9.4MiB for G1),
	// then malloc is tried first and b is reduced if it fails
	#define MCL_MSM_MAX_STACK_TBL_BYTE (size_t(256) << 10)
#endif

/*
	Extract b bits from yVec[i] starting at the pos-th bit as a signed digit d:
	d = v + c where v is the b-bit value and c is the (pos-1)-th bit (the carry from the lower window),
	and d -= 2^b if the top bit of v is set (= the carry into the upper window),
	so |d| <= 2^(b-1) and tbl needs tblN = 2^(b-1) entries.
	(The lower pos bits are represented in [-2^(pos-1), 2^(pos-1)] by the lower windows, so
	the carry into this window is 1 iff the (pos-1)-th bit is set.)
	tbl[|d|-1] += sign(d) xVec[i]
	win (+)= tbl[0] + 2 tbl[1] + 3 tbl[2] + ... + tblN tbl[tblN-1]
	isTop: the top window has no carry out, so d = v + c in [0, 2^rem] is used as is
	(rem = the bit size of the window <= b) and the caller passes tblN = 2^rem.
*/
namespace local {

// cast p to T* without -Wcast-align (p must be aligned for T)
template<class T>
T *alignedCast(void *p) { return (T*)p; }

// msmSign, msmIdxMask and msmNone are defined in ec.hpp (used by ec::MsmKernel)

/*
	return (|d| - 1) | (d < 0 ? msmSign : 0), or msmNone if d = 0
	see mulVecUpdateTable for the signed digit d
*/
inline uint32_t getSignedDigit(const Unit *y, size_t yUnitSize, size_t pos, size_t b, bool isTop)
{
	const size_t full = size_t(1) << b;
	const Unit mask = Unit(full - 1);
	// read the bits [pos - 1, pos + b) at once (b + 1 <= UnitBitSize)
	assert(b < UnitBitSize);
	size_t v, c;
	if (pos > 0) {
		const Unit w = fp::getUnitAt(y, yUnitSize, pos - 1);
		c = size_t(w & 1);
		v = size_t((w >> 1) & mask);
	} else {
		c = 0;
		v = size_t(y[0] & mask);
	}
	if (isTop || v < full / 2) {
		const size_t d = v + c; // d <= 2^(b-1) (<= 2^rem if isTop)
		return d ? uint32_t(d - 1) : msmNone;
	} else {
		const size_t d = full - v - c; // d <= 2^(b-1)
		return d ? uint32_t(d - 1) | msmSign : msmNone;
	}
}

/*
	the digit d (the return value of getSignedDigit) of -y if neg && neg[i], otherwise d
	neg: the signs of the scalars (neg[i] = 1: the i-th scalar is -yVec[i], otherwise 0), 0 if all the scalars are non-negative
	the sign is put on the digit (not on the point), so the points do not depend on the scalars
	(no branch on neg[i]: the signs are not predictable)
*/
inline uint32_t msmApplySign(uint32_t d, const uint8_t *neg, size_t i)
{
	if (neg == 0) return d;
	const uint32_t s = uint32_t(neg[i]) << 31;
	return d == msmNone ? d : (d ^ s);
}

/*
	D[i] = msmApplySign(D[i], neg, perm ? perm[i] : i) for i in [0, n)
	not inlined: the loop in mulVecUpdateTableBatch makes mulVec of Fr (neg = 0) about 2% slower (gcc 14, the generated code of the other loops changes)
*/
#ifdef _MSC_VER
__declspec(noinline)
#else
__attribute__((noinline))
#endif
inline void msmApplySignVec(uint32_t *D, const uint8_t *neg, const uint32_t *perm, size_t n)
{
	for (size_t i = 0; i < n; i++) {
		D[i] = msmApplySign(D[i], neg, perm ? perm[i] : i);
	}
}

#if defined(__GNUC__) && !defined(__clang__) && !defined(__EMSCRIPTEN__)
	// avoid gcc false positive when inlined into mulVecUpdateTableSmall (tbl[0..tblN-1] are cleared there)
	#pragma GCC diagnostic push
	#pragma GCC diagnostic ignored "-Wmaybe-uninitialized"
#endif
// win (+)= tbl[0] + 2 tbl[1] + 3 tbl[2] + ... + tblN tbl[tblN-1]
template<class G>
void mulVecReduceTable(G& win, const G *tbl, size_t tblN, bool first)
{
	G sum = tbl[tblN - 1];
	if (first) {
		win = sum;
	} else {
		win += sum;
	}
	for (size_t i = 1; i < tblN; i++) {
		sum += tbl[tblN - 1 - i];
		win += sum;
	}
}
#if defined(__GNUC__) && !defined(__clang__) && !defined(__EMSCRIPTEN__)
	#pragma GCC diagnostic pop
#endif

} // mcl::ec::local

/*
	perm: the indexes of the m scalars which may have a non-zero digit in this window (see msmSortByBitSize), 0: all the m scalars
*/
template<class G>
void mulVecUpdateTable(G& win, G *tbl, size_t tblN, size_t b, const G *xVec, const Unit *yVec, size_t yUnitSize, size_t next, size_t pos, const uint32_t *perm, size_t m, bool first, bool isTop, const uint8_t *neg = 0)
{
	for (size_t i = 0; i < tblN; i++) {
		tbl[i].clear();
	}
	for (size_t j = 0; j < m; j++) {
		const size_t i = perm ? perm[j] : j;
		const uint32_t d = local::msmApplySign(local::getSignedDigit(yVec + next * i, yUnitSize, pos, b, isTop), neg, i);
		if (d == local::msmNone) continue;
		const size_t k = d & local::msmIdxMask;
		assert(k < tblN);
		if (d & local::msmSign) {
			tbl[k] -= xVec[i];
		} else {
			tbl[k] += xVec[i];
		}
	}
	local::mulVecReduceTable(win, tbl, tblN, first);
}

/*
	batch affine addition for the bucket method (see mulVecUpdateTableBatch)
*/
#ifndef MCL_MSM_MIN_SPLIT_N
	// use the bucket method (mulVecGLVlarge) if the number of the split scalars (n * splitN) >= MCL_MSM_MIN_SPLIT_N, otherwise the NAF method (EcT::mulVecN)
	// the bucket method (b = 5) is faster than the NAF method from about 64 to 80 split scalars (x64, BLS12-381 / BN254 G1)
	#define MCL_MSM_MIN_SPLIT_N 80
#endif
#ifndef MCL_MSM_MIN_SPLIT_N_NO_BATCH
	// the same threshold for the group without the batch affine addition (GT = GroupMtoA<Fp12>: the bucket addition and the reduction are the same Fp12 mul),
	// the bucket method is faster than the NAF method from about 56 to 64 elements (224 to 256 split scalars with splitN = 4) on x64 (BLS12-381 / BN254 GT)
	#define MCL_MSM_MIN_SPLIT_N_NO_BATCH 256
#endif
#ifndef MCL_MSM_BATCH_MIN_N
	// use the batch affine addition if the number of (split) scalars >= MCL_MSM_BATCH_MIN_N (the generic kernel; a SIMD kernel may have its own MsmKernel::batchMinN)
	// the batch affine addition is faster than the Jacobi mixed addition from about 115 (BLS12-381) to 190 (BN254, but the loss is 1% at 128) split scalars on x64 (the fixed cost of the inversions),
	// and from about 64 on wasm (the inversion is cheap)
	#define MCL_MSM_BATCH_MIN_N 128
#endif
#ifndef MCL_MSM_NO_SPLIT_PAR_MIN_THREAD
	/*
		the GLV class with splitN > 2 (GLV2: G2) does not split the scalars if n >= GLV::getNoSplitMinN() (sequential)
		or if n >= max(MCL_MSM_PAR_MIN_N, MCL_MSM_NO_SPLIT_PAR_WORK / maxThreads) and the parallel-for has maxThreads >= MCL_MSM_NO_SPLIT_PAR_MIN_THREAD threads
		(the split is faster for small n with a few threads: the break-even n is about 1024, 512, 256 and 128 for 4, 8, 16 and 56 threads on x64).
		The split does not reduce the number of the additions for large n (4 n points * 64 bits = n points * 256 bits with the same window size),
		so its preprocess (mulLambda and split, which are sequential) is a loss
	*/
	#define MCL_MSM_NO_SPLIT_PAR_MIN_THREAD 4
#endif
#ifndef MCL_MSM_NO_SPLIT_PAR_WORK
	#define MCL_MSM_NO_SPLIT_PAR_WORK 4096
#endif
#ifndef MCL_MSM_BATCH_CHUNK
	// the number of entries folded at once (the work array S has this number of points)
	#define MCL_MSM_BATCH_CHUNK 8192
#endif
#ifndef MCL_MSM_PAR_MIN_CHUNK
	/*
		the min number of the (split) scalars of a point chunk of the parallel mulVec (mulVecCorePar; the parallel-for of ec::setParallelFor)
		256 with the thread pool of parallelForThread (a run of the parallel-for costs tens of usec),
		2048 if the threads are created at each run (about 26 usec per thread on x64 Linux, 21-25 usec on Windows)
	*/
	#ifndef MCL_THREAD_POOL
		#error "MCL_THREAD_POOL is not defined (include mcl/config.hpp)"
	#endif
	#if MCL_THREAD_POOL == 0
		#define MCL_MSM_PAR_MIN_CHUNK 2048
	#else
		#define MCL_MSM_PAR_MIN_CHUNK 256
	#endif
#endif
#ifndef MCL_MSM_PAR_MIN_N
	/*
		the min number of the (split) scalars of the parallel mulVec (the windows are the tasks if the points are not split into chunks)
		128 with the thread pool of parallelForThread, otherwise two chunks
	*/
	#ifndef MCL_THREAD_POOL
		#error "MCL_THREAD_POOL is not defined (include mcl/config.hpp)"
	#endif
	#if MCL_THREAD_POOL == 0
		#define MCL_MSM_PAR_MIN_N (2 * MCL_MSM_PAR_MIN_CHUNK)
	#else
		#define MCL_MSM_PAR_MIN_N 128
	#endif
#endif
#ifndef MCL_MSM_PAR_SMALL_MAX_THREAD
	/*
		the max number of the threads of the parallel mulVec of n (split) scalars is max(MCL_MSM_PAR_SMALL_MAX_THREAD, n / MCL_MSM_PAR_THREAD_WORK)
		(see msmParMaxThreads; 0: no limit).
		A small mulVec gains little from many threads (64 points of G1 of BLS12-381 on Xeon w9-3495X: 826 / 208 / 162 / 145 usec for 1 / 8 / 16 / 56 threads,
		4096 points: 11766 / 2188 / 1962 usec for 1 / 16 / 56 threads), while waking many cores slows the sequential code of the caller after the call
		(the max turbo frequency goes down with the number of the active cores: 1.1 times slower for 16 cores, 1.4 for 28 and 1.6 for 56 on that CPU),
		so an application of small circuits was slower with 56 threads than with 1 thread.
	*/
	#define MCL_MSM_PAR_SMALL_MAX_THREAD 16
#endif
#ifndef MCL_MSM_PAR_THREAD_WORK
	#define MCL_MSM_PAR_THREAD_WORK 512
#endif
#ifndef MCL_MSM_PAR_SLOW_RATIO
	/*
		CPUs with performance and efficiency cores (bint::getCoreNum, only Apple M4 family now) only: a task of the parallel mulVec on an efficiency core takes about
		MCL_MSM_PAR_SLOW_RATIO times as long as on a performance core (about 3 on M4 Pro), see msmParChunks. 0: the cores are not distinguished
	*/
	#define MCL_MSM_PAR_SLOW_RATIO 3
#endif
#ifndef MCL_MSM_PAR_SHORT_TASK
	/*
		CPUs with performance and efficiency cores only: a task of at most MCL_MSM_PAR_SHORT_TASK additions (n / C + 2^b) is short, see msmParChunks
		(on M4 Pro, the model of the short tasks is good for the tasks of 320 and 1280 additions and bad for those of 60k (G2) and 590k (G1) additions)
	*/
	#define MCL_MSM_PAR_SHORT_TASK 8192
#endif
#ifndef MCL_MSM_BATCH_SUB
	// the number of pairs sharing one inversion
	#define MCL_MSM_BATCH_SUB 512
#endif
#ifndef MCL_MSM_PREFETCH_DIST
	// the distance (in pairs) of the software prefetch of the points of addAffineBatch (0: no prefetch)
	#if defined(__wasm__)
		// wasm has no prefetch instruction (__builtin_prefetch is a no-op)
		#define MCL_MSM_PREFETCH_DIST 0
	#else
		#define MCL_MSM_PREFETCH_DIST 16
	#endif
#endif
#ifndef MCL_MSM_PREFETCH_MIN_BYTE
	/*
		use the software prefetch if the byte size of the points (n * sizeof(G)) >= this value
		(the reads of the points at the level 0 are random; on Apple M4 Pro (L2 16 MiB) the prefetch is neutral
		if the points are in the L2 and saves 11-15% from 2^17 points (BLS12-381 18 MiB, BN254 12 MiB), 2-5% at 2^16)
	*/
	#define MCL_MSM_PREFETCH_MIN_BYTE (6u << 20)
#endif
#ifndef MCL_CACHE_LINE_SIZE
	// the size of a cache line (used by the software prefetch; Apple silicon has 128-byte lines)
	#if defined(__APPLE__) && defined(__aarch64__)
		#define MCL_CACHE_LINE_SIZE 128
	#else
		#define MCL_CACHE_LINE_SIZE 64
	#endif
#endif

namespace local {

// the large buffers of mulVec are the kept buffers of a slot (MsmSlot in msm_slot.hpp): mallocLarge and MsmSlotHolder are defined there

// prefetch the cache line of p for reading (PREFETCHT0 on x64, PRFM PLDL1KEEP on AArch64)
inline void prefetchRead(const void *p)
{
#if defined(__GNUC__) || defined(__clang__)
	__builtin_prefetch(p, 0, 3);
#elif defined(_MSC_VER) && (defined(_M_X64) || defined(_M_IX86))
	_mm_prefetch((const char*)p, _MM_HINT_T0);
#elif defined(_MSC_VER) && defined(_M_ARM64)
	__prefetch(p);
#else
	(void)p;
#endif
}

/*
	the layouts of a point of the generic kernels of the batch affine addition (T of addAffineBatch):
	MsmPtG<G>: G itself (affine (z = 1) or zero (z = 0))
	MsmPtXY<G>: (x, y) only (2/3 of G: 64 bytes for a 256-bit Fp, so a point is one cache line and z is not read).
	  the zero point is (0, 0) (the all-zero bytes), so the curve must not have the point (0, 0) (b != 0).
	  a point of order 2 (y = 0, x != 0) is not the zero point, so it is handled correctly.
*/
template<class G>
struct MsmPtG {
	typedef typename G::Fp F;
	typedef G Pt;
	static bool isZero(const Pt& P) { return P.z.isZero(); }
	static void setOne(Pt& P, const F& one) { P.z = one; }
	static void clear(Pt& P) { P.clear(); }
};
template<class G>
struct MsmPtXY {
	typedef typename G::Fp F;
	struct Pt {
		F x, y;
	};
	static bool isZero(const Pt& P) { return P.y.isZero() && P.x.isZero(); }
	static void setOne(Pt&, const F&) {}
	static void clear(Pt& P) { P.x.clear(); P.y.clear(); }
};

// prefetch the cache lines of the point base[i & msmIdxMask] (sizeof(Pt) bytes, not aligned to a cache line)
template<class Pt>
inline void prefetchPoint(const Pt *base, uint32_t i)
{
	if (i == msmNone) return;
	const size_t L = MCL_CACHE_LINE_SIZE;
	const uintptr_t p = (uintptr_t)&base[i & msmIdxMask];
	const uintptr_t last = (p + sizeof(Pt) - 1) & ~(L - 1);
	for (uintptr_t q = p & ~(L - 1); q <= last; q += L) prefetchRead((const void*)q);
}

/*
	the lambda formula of the batch affine addition (st = 0 of addAffineBatch):
	r = A + B (A = base[a & msmIdxMask], B = base[b & msmIdxMask], the sign bit of a is applied to A.y)
	lambda = num * d (d = 1/(B.x - A.x) or 1/(2 A.y)), x3 = lambda^2 - A.x - B.x, y3 = lambda (A.x - x3) - A.y
	all the inputs are read before r is written (see the overlap condition of addAffineBatch)
	T: the layout of a point (MsmPtG or MsmPtXY)
*/
template<class T>
inline void addAffineLambda(typename T::Pt& r, const typename T::Pt& A, const typename T::Pt& B, uint32_t a, const typename T::F& num, const typename T::F& d, const typename T::F& one)
{
	typedef typename T::F F;
	F lambda, x3, t;
	F::mul(lambda, num, d);
	F::sqr(x3, lambda);
	x3 -= A.x;
	x3 -= B.x; // = lambda^2 - 2 A.x if doubling
	F::sub(t, A.x, x3);
	t *= lambda;
	if (a & msmSign) t += A.y; else t -= A.y; // y3 = lambda (x1 - x3) - y1
	r.x = x3;
	r.y = t;
	T::setOne(r, one);
}

/*
	addAffineLambda of two pairs with the operations interleaved:
	the chain lambda -> x3 -> y3 of a pair is latency bound (mul, sqr, mul are dependent), so two independent chains
	are interleaved to fill the pipeline (BN254 on x64: the pair addition is 11-13% faster than two addAffineLambda
	and mulVec is 5-8% faster; 3 or 4 pairs with arrays and loops are slower than this hand-written version)
	all the inputs of both pairs are read before r0 and r1 are written
*/
template<class T>
inline void addAffineLambda2(typename T::Pt& r0, const typename T::Pt& A0, const typename T::Pt& B0, uint32_t a0, const typename T::F& num0, const typename T::F& d0,
	typename T::Pt& r1, const typename T::Pt& A1, const typename T::Pt& B1, uint32_t a1, const typename T::F& num1, const typename T::F& d1, const typename T::F& one)
{
	typedef typename T::F F;
	F l0, l1, x0, x1, t0, t1;
	F::mul(l0, num0, d0);
	F::mul(l1, num1, d1);
	F::sqr(x0, l0);
	F::sqr(x1, l1);
	x0 -= A0.x;
	x1 -= A1.x;
	x0 -= B0.x;
	x1 -= B1.x;
	F::sub(t0, A0.x, x0);
	F::sub(t1, A1.x, x1);
	t0 *= l0;
	t1 *= l1;
	if (a0 & msmSign) t0 += A0.y; else t0 -= A0.y;
	if (a1 & msmSign) t1 += A1.y; else t1 -= A1.y;
	r0.x = x0;
	r0.y = t0;
	T::setOne(r0, one);
	r1.x = x1;
	r1.y = t1;
	T::setOne(r1, one);
}

// the special cases of the batch affine addition (st = 1: r = P(a), 2: r = P(b), 3: r = 0)
template<class T>
inline void addAffineSpecial(typename T::Pt& r, const typename T::Pt *base, uint32_t a, uint32_t b, uint8_t st, const typename T::F& one)
{
	typedef typename T::F F;
	typedef typename T::Pt Pt;
	const uint32_t src = (st == 1) ? a : (st == 2) ? b : msmNone;
	if (src == msmNone || T::isZero(base[src & msmIdxMask])) {
		T::clear(r);
		return;
	}
	const Pt& A = base[src & msmIdxMask];
	if (src & msmSign) {
		F::neg(r.y, A.y);
	} else {
		r.y = A.y;
	}
	r.x = A.x;
	T::setOne(r, one);
}

/*
	R[j] = P(ia[j]) + P(ib[j]) for j in [0, m)
	where P(i) = (i & msmSign) ? -base[i & msmIdxMask] : base[i & msmIdxMask] and P(msmNone) = 0
	T: the layout of a point (MsmPtG<G> or MsmPtXY<G>)
	base[*] must be affine or zero, then R[j] is affine or zero
	R may overlap base if &R[j] <= &base[ia[j] & msmIdxMask], &base[ib[j] & msmIdxMask] for all j
	(the inputs of the j-th pair are read before R[j] is written and R[0], R[1], ... are written in this order)
	work: Fp[3 * MCL_MSM_BATCH_SUB]
	cost: 5M + 1S + inv/MCL_MSM_BATCH_SUB per pair
	prefetch: software prefetch of the points MCL_MSM_PREFETCH_DIST pairs ahead (for a large base)
*/
template<bool prefetch, class T, class G>
void addAffineBatch(typename T::Pt *R, const typename T::Pt *base, const uint32_t *ia, const uint32_t *ib, size_t m, typename G::Fp *work)
{
	typedef typename G::Fp F;
	typedef typename T::Pt Pt;
	const size_t SUB = MCL_MSM_BATCH_SUB;
	F *d = work; // the denominator of lambda, then its inverse
	F *num = work + SUB; // the numerator of lambda
	F *prod = work + 2 * SUB;
	uint8_t st[SUB]; // 0: R = lambda formula, 1: R = P(ia), 2: R = P(ib), 3: R = 0
	const F one(1);
	for (size_t j0 = 0; j0 < m; j0 += SUB) {
		const size_t mm = (m - j0 < SUB) ? m - j0 : SUB;
		// classify the pairs and compute d and num
		for (size_t j = 0; j < mm; j++) {
			/*
				software prefetch of the points of the pair j0 + j + MCL_MSM_PREFETCH_DIST
				(the reads of base at the level 0 are random and a large base exceeds the cache)
			*/
			if (prefetch && MCL_MSM_PREFETCH_DIST > 0 && j0 + j + MCL_MSM_PREFETCH_DIST < m) {
				prefetchPoint(base, ia[j0 + j + MCL_MSM_PREFETCH_DIST]);
				prefetchPoint(base, ib[j0 + j + MCL_MSM_PREFETCH_DIST]);
			}
			const uint32_t a = ia[j0 + j];
			const uint32_t bb = ib[j0 + j];
			if (bb == msmNone || T::isZero(base[bb & msmIdxMask])) {
				st[j] = 1;
				d[j] = one;
				continue;
			}
			if (a == msmNone || T::isZero(base[a & msmIdxMask])) {
				st[j] = 2;
				d[j] = one;
				continue;
			}
			const Pt& A = base[a & msmIdxMask];
			const Pt& B = base[bb & msmIdxMask];
			F::sub(d[j], B.x, A.x);
			F ya, yb;
			if (a & msmSign) F::neg(ya, A.y); else ya = A.y;
			if (bb & msmSign) F::neg(yb, B.y); else yb = B.y;
			if (!d[j].isZero()) {
				F::sub(num[j], yb, ya);
				st[j] = 0;
				continue;
			}
			if (ya == yb) {
				// doubling: lambda = (3x^2 + a) / (2y)
				F::mul2(d[j], ya);
				if (d[j].isZero()) {
					st[j] = 3; // the point of order 2
					d[j] = one;
					continue;
				}
				F t;
				F::sqr(t, A.x);
				F::mul2(num[j], t);
				num[j] += t;
				if (G::specialA_ != Zero) num[j] += G::a_;
				st[j] = 0;
			} else {
				st[j] = 3; // A = -B
				d[j] = one;
			}
		}
		mcl::local::invVecWork<false>(d, d, mm, prod); // d[j] = 1/d[j] (d[j] != 0)
		/*
			compute R: two pairs at once (addAffineLambda2) if both are the lambda formula (almost always),
			otherwise one by one (the order of the writes R[j0], R[j0 + 1], ... is kept, see the overlap condition)
		*/
		size_t j = 0;
		for (; j + 2 <= mm; j += 2) {
			const uint32_t a0 = ia[j0 + j];
			const uint32_t b0 = ib[j0 + j];
			const uint32_t a1 = ia[j0 + j + 1];
			const uint32_t b1 = ib[j0 + j + 1];
			if ((st[j] | st[j + 1]) == 0) {
				addAffineLambda2<T>(R[j0 + j], base[a0 & msmIdxMask], base[b0 & msmIdxMask], a0, num[j], d[j],
					R[j0 + j + 1], base[a1 & msmIdxMask], base[b1 & msmIdxMask], a1, num[j + 1], d[j + 1], one);
				continue;
			}
			if (st[j] == 0) {
				addAffineLambda<T>(R[j0 + j], base[a0 & msmIdxMask], base[b0 & msmIdxMask], a0, num[j], d[j], one);
			} else {
				addAffineSpecial<T>(R[j0 + j], base, a0, b0, st[j], one);
			}
			if (st[j + 1] == 0) {
				addAffineLambda<T>(R[j0 + j + 1], base[a1 & msmIdxMask], base[b1 & msmIdxMask], a1, num[j + 1], d[j + 1], one);
			} else {
				addAffineSpecial<T>(R[j0 + j + 1], base, a1, b1, st[j + 1], one);
			}
		}
		if (j < mm) {
			const uint32_t a = ia[j0 + j];
			const uint32_t bb = ib[j0 + j];
			if (st[j] == 0) {
				addAffineLambda<T>(R[j0 + j], base[a & msmIdxMask], base[bb & msmIdxMask], a, num[j], d[j], one);
			} else {
				addAffineSpecial<T>(R[j0 + j], base, a, bb, st[j], one);
			}
		}
	}
}

struct MsmPart {
	uint32_t k; // bucket index
	uint32_t start; // the position of the first point
	uint32_t cnt; // the number of points
};

// tbl (+)= P(i) where P(i) = (i & msmSign) ? -base[i & msmIdxMask] : base[i & msmIdxMask]
template<class G>
void msmAddToBucket(G& tbl, const G *base, uint32_t i)
{
	const G& P = base[i & msmIdxMask];
	if (tbl.isZero()) {
		tbl = P;
		if (i & msmSign) G::neg(tbl, tbl);
	} else if (i & msmSign) {
		tbl -= P;
	} else {
		tbl += P;
	}
}

/*
	the generic kernel (ec::MsmKernel) of the batch affine addition:
	the layout of a point is G (affine or zero) and the additions are done by addAffineBatch and msmAddToBucket
	(used only if the curve has the point (0, 0), otherwise MsmXYKernel)
*/
template<class G>
struct MsmGenericKernel {
	template<bool prefetch>
	static void addPairs(void *R, const void *base, const uint32_t *ia, const uint32_t *ib, size_t m, void *work)
	{
		addAffineBatch<prefetch, MsmPtG<G>, G>((G*)R, (const G*)base, ia, ib, m, (typename G::Fp*)work);
	}
	static void addToBucket(void *tbl, const void *base, uint32_t i)
	{
		msmAddToBucket(*(G*)tbl, (const G*)base, i);
	}
	// n: the number of the points of the base (the software prefetch is used if the base is large)
	static void set(ec::MsmKernel& kn, size_t n)
	{
		kn.pointSize = sizeof(G);
		kn.workSize = sizeof(typename G::Fp) * 3 * MCL_MSM_BATCH_SUB;
		kn.cvtBase = 0;
		kn.addPairs = (n * sizeof(G) >= MCL_MSM_PREFETCH_MIN_BYTE) ? addPairs<true> : addPairs<false>;
		kn.addToBucket = addToBucket;
		kn.getBucketSize = 0;
		kn.batchMinN = 0;
		kn.cvtBaseGLV = 0;
		kn.minBitSize = 0;
	}
};

/*
	the generic kernel with the layout (x, y) (MsmPtXY):
	the points are 2/3 of G (one cache line for a 256-bit Fp), so the random reads of the level 0, the work array S and the bucket table touch less memory.
	the zero point, the doubling and A = -B are handled in the same way as MsmGenericKernel.
	xVec is converted once by cvtBase (or by cvtBaseGLV with the GLV endomorphism and the signs: the fused path of mulVecGLVlarge).
*/
template<class G>
struct MsmXYKernel {
	typedef typename G::Fp F;
	typedef MsmPtXY<G> T;
	typedef typename T::Pt Pt;
	template<bool prefetch>
	static void addPairs(void *R, const void *base, const uint32_t *ia, const uint32_t *ib, size_t m, void *work)
	{
		addAffineBatch<prefetch, T, G>((Pt*)R, (const Pt*)base, ia, ib, m, (F*)work);
	}
	static void addToBucket(void *_tbl, const void *base, uint32_t i)
	{
		G& tbl = *(G*)_tbl;
		const Pt& P = ((const Pt*)base)[i & msmIdxMask];
		if (T::isZero(P)) return;
		if (tbl.isZero()) {
			tbl.x = P.x;
			if (i & msmSign) F::neg(tbl.y, P.y); else tbl.y = P.y;
			tbl.z = 1;
			return;
		}
		G Q;
		Q.x = P.x;
		Q.y = P.y;
		Q.z = 1;
		if (i & msmSign) {
			tbl -= Q;
		} else {
			tbl += Q;
		}
	}
	static void setPt(Pt& d, const G& P)
	{
		if (P.z.isZero()) {
			T::clear(d);
		} else {
			d.x = P.x;
			d.y = P.y;
		}
	}
	static void cvtBase(void *dst, const void *xVec, size_t n)
	{
		Pt *d = (Pt*)dst;
		const G *x = (const G*)xVec;
		for (size_t i = 0; i < n; i++) setPt(d[i], x[i]);
	}
	// see ec::MsmKernel::cvtBaseGLV (called only for the GLV of GLV1T<G>)
	static void cvtBaseGLV(void *dst, const void *xVec, size_t n, const uint8_t *neg)
	{
		Pt *d = (Pt*)dst;
		const G *x = (const G*)xVec;
		const F& rw = GLV1T<G>::rw;
		for (size_t i = 0; i < n; i++) {
			const G& P = x[i];
			Pt& d0 = d[i];
			Pt& d1 = d[n + i];
			const uint32_t f = neg[i];
			// the points of the zero (split) scalars are not read (many in a witness of zkSNARK), so they are not converted
			const bool useA = (f & msmZeroA) == 0;
			const bool useB = (f & msmZeroB) == 0;
			if (P.z.isZero()) {
				T::clear(d0);
				T::clear(d1);
				continue;
			}
			if (!useA && !useB) continue;
			F negY;
			F::neg(negY, P.y); // always (the signs of random scalars are not predictable)
			if (useA) {
				d0.x = P.x;
				d0.y = (f & 1) ? negY : P.y;
			}
			if (useB) {
				F::mul(d1.x, P.x, rw);
				d1.y = (f & 2) ? negY : P.y;
			}
		}
	}
	static size_t getBucketSize(size_t n, size_t maxBitSize, size_t)
	{
		return glvGetBucketSizeByCost(n, maxBitSize, sizeof(Pt), msmCostParamBatch());
	}
	// n: the number of the points of the base (the software prefetch is used if the base is large)
	static const ec::MsmKernel* get(size_t n)
	{
		static const ec::MsmKernel kn[2] = {
			{ sizeof(Pt), sizeof(F) * 3 * MCL_MSM_BATCH_SUB, cvtBase, addPairs<false>, addToBucket, getBucketSize, 0, cvtBaseGLV, 0 },
			{ sizeof(Pt), sizeof(F) * 3 * MCL_MSM_BATCH_SUB, cvtBase, addPairs<true>, addToBucket, getBucketSize, 0, cvtBaseGLV, 0 },
		};
		return &kn[n * sizeof(Pt) >= MCL_MSM_PREFETCH_MIN_BYTE ? 1 : 0];
	}
};

// the threshold of the batch affine addition (the number of the (split) scalars) of the kernel (0: the generic one)
inline size_t msmBatchMinN(const ec::MsmKernel *kernel)
{
	return (kernel && kernel->batchMinN) ? kernel->batchMinN : MCL_MSM_BATCH_MIN_N;
}

// work buffers for mulVecUpdateTableBatch
template<class G>
struct MsmBatchWork {
	static const size_t CHUNK = MCL_MSM_BATCH_CHUNK;
	ec::MsmKernel kn; // the kernel of the batch affine addition
	size_t chunk; // min(CHUNK, n): the max number of the entries of idx processed at once (the fixed cost of the buffers is small for small n)
	size_t tblN; // the max number of the buckets of a window (2^b)
	size_t chainN; // the max number of the chains of the batched reduction (msmReduceChainN(tblN))
	uint32_t *D; // [n] (bucket | sign) of each scalar
	uint32_t *idx; // [n] the indexes of the scalars sorted by bucket
	uint32_t *off; // [tblN + 1] the offset of each bucket in idx
	uint32_t *ia; // [max(chunk, 2 chainN)] the pairs of the current level (or of a step of the reduction)
	uint32_t *ib; // [max(chunk, 2 chainN)]
	MsmPart *part[2]; // [chunk + 1] the parts (a bucket in the chunk) of the current and next level
	void *S; // [(chunk + chunk / 3) * kn.pointSize] points followed by saved odd tails (64-byte aligned)
	void *work; // [kn.workSize] the work area of kn.addPairs (64-byte aligned)
	void *base; // [n * kn.pointSize] xVec converted by kn.cvtBase (0 if kn.cvtBase == 0)
	/*
		[(tblN + 4 chainN) * kn.pointSize] the bucket table of a window in the layout of the kernel (64-byte aligned),
		followed by the two state buffers (2 chainN points each) of the batched reduction
		(the base of addPairs is one array, so the table and the states are in the same array)
	*/
	void *tbl;
	uint8_t *filled; // [tblN] 1 if tbl[k] has a point
	uint32_t *pendK; // [pendMax] the buckets of the pending additions (a bucket split by a chunk boundary gets two or more points)
	G *pendQ; // [pendMax] the sums of the pending additions (Jacobi)
	size_t pendN;
	size_t pendMax; // the number of the chunk boundaries + 1
	size_t n_; // of prepare
	bool allocBase_; // of prepare
	/*
		the first half of init: set the parameters and return the byte size of the buffer of setBuf (0 if n is too large)
		kernel: the SIMD kernel (0: the generic one), hasBase: the caller gives the points in the layout of the kernel (base is not allocated)
		(the buffer is given by the caller because it comes from the kept buffers of the slot: see msm_slot.hpp)
	*/
	size_t prepare(size_t n, size_t tblN, const ec::MsmKernel *kernel, bool hasBase = false)
	{
		if (n >= msmIdxMask) return 0;
		if (kernel) {
			kn = *kernel;
		} else {
			MsmGenericKernel<G>::set(kn, n);
		}
		this->tblN = tblN;
		chainN = msmReduceChainN(tblN);
		chunk = (n < CHUNK) ? n : CHUNK;
		pendMax = n / chunk + 2;
		pendN = 0;
		n_ = n;
		allocBase_ = kn.cvtBase && !hasBase;
		const size_t pairN = (chunk > 2 * chainN) ? chunk : 2 * chainN; // the size of ia and ib
		const size_t align = 64;
		const size_t sSize = (kn.pointSize * (chunk + chunk / 3) + align - 1) / align * align;
		const size_t wSize = (kn.workSize + align - 1) / align * align;
		const size_t bSize = allocBase_ ? (kn.pointSize * n + align - 1) / align * align : 0;
		const size_t tSize = (kn.pointSize * (tblN + 4 * chainN) + align - 1) / align * align;
		const size_t qSize = (sizeof(G) * pendMax + align - 1) / align * align;
		size_t size = align + sSize + wSize + bSize + tSize + qSize;
		size += sizeof(uint32_t) * (2 * n + (tblN + 1) + 2 * pairN + pendMax) + sizeof(MsmPart) * 2 * (chunk + 1) + tblN;
		return size;
	}
	// the second half of init: split the buffer buf of the size returned by prepare into the work arrays
	void setBuf(void *buf)
	{
		const size_t n = n_;
		const size_t pairN = (chunk > 2 * chainN) ? chunk : 2 * chainN;
		const size_t align = 64;
		const size_t sSize = (kn.pointSize * (chunk + chunk / 3) + align - 1) / align * align;
		const size_t wSize = (kn.workSize + align - 1) / align * align;
		const bool allocBase = allocBase_;
		const size_t bSize = allocBase ? (kn.pointSize * n + align - 1) / align * align : 0;
		const size_t tSize = (kn.pointSize * (tblN + 4 * chainN) + align - 1) / align * align;
		const size_t qSize = (sizeof(G) * pendMax + align - 1) / align * align;
		char *p = (char*)(((uintptr_t)buf + align - 1) & ~(uintptr_t)(align - 1));
		// p is aligned to 64 and the sizes before pendQ are multiples of 64 (the rest are arrays of uint32_t), so alignedCast is safe
		S = p; p += sSize;
		work = p; p += wSize;
		base = allocBase ? p : 0; p += bSize;
		tbl = p; p += tSize;
		pendQ = alignedCast<G>(p); p += qSize;
		D = alignedCast<uint32_t>(p); p += sizeof(uint32_t) * n;
		idx = alignedCast<uint32_t>(p); p += sizeof(uint32_t) * n;
		off = alignedCast<uint32_t>(p); p += sizeof(uint32_t) * (tblN + 1);
		ia = alignedCast<uint32_t>(p); p += sizeof(uint32_t) * pairN;
		ib = alignedCast<uint32_t>(p); p += sizeof(uint32_t) * pairN;
		pendK = alignedCast<uint32_t>(p); p += sizeof(uint32_t) * pendMax;
		part[0] = alignedCast<MsmPart>(p); p += sizeof(MsmPart) * (chunk + 1);
		part[1] = alignedCast<MsmPart>(p); p += sizeof(MsmPart) * (chunk + 1);
		filled = (uint8_t*)p;
	}
	// the i-th point of tbl
	char *pt(size_t i) const { return (char*)tbl + i * kn.pointSize; }
	// clear the table of B buckets (the zero point is all-zero bytes in the layout of the kernel)
	void clearTbl(size_t B)
	{
		assert(B <= tblN);
		memset(tbl, 0, kn.pointSize * B);
		memset(filled, 0, B);
		pendN = 0;
	}
	/*
		tbl[k] (+)= src (a point in the layout of the kernel)
		the first point of a bucket is copied, the others (a bucket split by chunk boundaries) are added by the Jacobi addition
		and converted back by flushPending
	*/
	void setBucket(size_t k, const void *src)
	{
		char *dst = pt(k);
		if (!filled[k]) {
			memcpy(dst, src, kn.pointSize);
			filled[k] = 1;
			return;
		}
		G *Q;
		if (pendN > 0 && pendK[pendN - 1] == k) {
			// the bucket spans three or more chunks
			Q = &pendQ[pendN - 1];
		} else {
			assert(pendN < pendMax);
			pendK[pendN] = uint32_t(k);
			Q = &pendQ[pendN++];
			Q->clear();
			kn.addToBucket(Q, dst, 0);
		}
		kn.addToBucket(Q, src, 0);
	}
	// tbl[pendK[j]] = pendQ[j] (normalized at once)
	void flushPending()
	{
		if (pendN == 0) return;
		G::normalizeVec(pendQ, pendQ, pendN);
		for (size_t j = 0; j < pendN; j++) {
			char *dst = pt(pendK[j]);
			if (kn.cvtBase) {
				kn.cvtBase(dst, &pendQ[j], 1);
			} else {
				memcpy(dst, &pendQ[j], kn.pointSize);
			}
		}
		pendN = 0;
	}
};

// the batch affine addition is available only for EcT (not for GroupMtoA)
template<class G>
struct MsmBatch {
	static const bool enabled = false;
	struct Work {
		ec::MsmKernel kn;
		void *base;
		Work() : kn(), base(0) {}
		size_t prepare(size_t, size_t, const ec::MsmKernel *, bool = false) { return 0; }
		void setBuf(void *) {}
	};
	static const ec::MsmKernel* getKernel(size_t, size_t = 0) { return 0; }
	static const ec::MsmKernel* getGenericKernel(size_t) { return 0; }
	static bool isNormalizedVec(const G *, size_t) { return false; }
};
template<class Fp, class Fr>
struct MsmBatch<EcT<Fp, Fr> > {
	static const bool enabled = true;
	typedef MsmBatchWork<EcT<Fp, Fr> > Work;
	/*
		the kernel for n (split) scalars: the SIMD kernel if set, otherwise the generic kernel of the layout (x, y),
		0 (MsmGenericKernel, the layout of G) if the curve has the point (0, 0)
		maxBitSize: the max bit size of the scalars (0: unknown), the SIMD kernel is not used if it is less than MsmKernel::minBitSize
	*/
	static const ec::MsmKernel* getKernel(size_t n, size_t maxBitSize = 0)
	{
		typedef EcT<Fp, Fr> G;
		if (G::msmKernel && (maxBitSize == 0 || maxBitSize >= G::msmKernel->minBitSize)) return G::msmKernel;
		return getGenericKernel(n);
	}
	// the kernel for n (split) scalars without the SIMD kernel
	static const ec::MsmKernel* getGenericKernel(size_t n)
	{
		typedef EcT<Fp, Fr> G;
#ifdef MCL_MSM_NO_XY_KERNEL
		(void)n;
		return 0;
#else
		if (G::b_.isZero()) return 0;
		return MsmXYKernel<G>::get(n);
#endif
	}
	// all the points are affine or zero
	static bool isNormalizedVec(const EcT<Fp, Fr> *xVec, size_t n)
	{
		for (size_t i = 0; i < n; i++) {
			if (!(xVec[i].z.isOne() || xVec[i].z.isZero())) return false;
		}
		return true;
	}
};

} // mcl::ec::local

/*
	the batched bucket reduction: win (+)= tbl[0] + 2 tbl[1] + ... + B tbl[B-1] (tbl = wk.tbl in the layout of the kernel, B = a power of 2)
	by M = msmReduceChainN(B) chains of the batch affine addition (2 additions of kn.addPairs per bucket instead of J+A and J+J of mulVecReduceTable).
	the buckets are split into M segments of L = B / M buckets. for the segment j = [jL, (j+1)L),
	  S_j = the running sum of the segment from the top (tbl[(j+1)L-1], then += tbl[(j+1)L-2], ...), W_j = the sum of the running sums,
	  U_j = S_j at the end (= the sum of the segment).
	then sum_k (k+1) tbl[k] = sum_j W_j + L sum_j j U_j (the running sum of the bucket k of the segment j is S_j + sum_{j' > j} U_j').
	each step advances all the chains by one call of kn.addPairs of 2 M pairs (W_j += S_j (old), S_j += tbl[i]):
	all the pairs read the states before the step, so the states are double-buffered (wk.tbl[B' + 2 M (0 or 1) + j], B' = wk.tblN).
	the zero point, the doubling and A = -B are handled by the kernel.
	the combination (M conversions to Jacobi, 2 M Jacobi additions and log2(L) doublings) is cheap for M <= 256.
	about 3.7x (BLS12-381, the AVX-512 kernel), 2.3x (BN254, AVX-512), 1.6x (the generic kernel) faster than mulVecReduceTable for B = 4096.
*/
template<class G>
void mulVecReduceTableBatch(G& win, local::MsmBatchWork<G>& wk, size_t B, bool first)
{
	using namespace local;
	const ec::MsmKernel& kn = wk.kn;
	const size_t M = msmReduceChainN(B);
	assert(M <= wk.chainN && B >= 2 * M && (B & (B - 1)) == 0);
	const size_t L = B / M;
	const uint32_t st[2] = { uint32_t(wk.tblN), uint32_t(wk.tblN + 2 * M) }; // the state buffers: S_j = st + j, W_j = st + M + j
	uint32_t *ia = wk.ia;
	uint32_t *ib = wk.ib;
	int cur = 0;
	// init: S_j = tbl[(j+1)L - 1], W_j = 0
	for (size_t j = 0; j < M; j++) {
		ia[j] = uint32_t((j + 1) * L - 1);
		ib[j] = msmNone;
		ia[M + j] = msmNone;
		ib[M + j] = msmNone;
	}
	kn.addPairs(wk.pt(st[cur]), wk.tbl, ia, ib, 2 * M, wk.work);
	// steps: W_j += S_j (old), S_j += tbl[(j+1)L - 1 - t]
	for (size_t t = 1; t < L; t++) {
		const uint32_t s = st[cur];
		for (size_t j = 0; j < M; j++) {
			ia[j] = s + uint32_t(j);
			ib[j] = uint32_t((j + 1) * L - 1 - t);
			ia[M + j] = s + uint32_t(M + j);
			ib[M + j] = s + uint32_t(j);
		}
		kn.addPairs(wk.pt(st[1 - cur]), wk.tbl, ia, ib, 2 * M, wk.work);
		cur = 1 - cur;
	}
	// final: F_j = W_j + S_j -> the other buffer, U_j = S_j
	const uint32_t s = st[cur];
	for (size_t j = 0; j < M; j++) {
		ia[j] = s + uint32_t(M + j);
		ib[j] = s + uint32_t(j);
	}
	kn.addPairs(wk.pt(st[1 - cur]), wk.tbl, ia, ib, M, wk.work);
	const uint32_t f = st[1 - cur];
	// R = sum_{j >= 1} j U_j by the running sum from the top (V = U_{M-1}, R = V, V += U_j, R += V, ...)
	G V, R, T;
	V.clear();
	kn.addToBucket(&V, wk.tbl, s + uint32_t(M - 1));
	R = V;
	for (size_t j = M - 2; j >= 1; j--) {
		kn.addToBucket(&V, wk.tbl, s + uint32_t(j));
		R += V;
	}
	// T = sum_j F_j + L R
	T.clear();
	for (size_t j = 0; j < M; j++) {
		kn.addToBucket(&T, wk.tbl, f + uint32_t(j));
	}
	for (size_t i = 1; i < L; i *= 2) G::dbl(R, R);
	T += R;
	if (first) {
		win = T;
	} else {
		win += T;
	}
}

/*
	the batch affine version of mulVecUpdateTable
	xVec[i] must be affine (z = 1) or zero
	1. D[i] = (bucket, sign) of the digit of yVec[i], off[k] = the offset of the bucket k (counting sort)
	2. idx[off[k] ...] = the indexes of the scalars whose bucket is k (with the sign bit)
	3. for each chunk of wk.chunk (= min(MCL_MSM_BATCH_CHUNK, n)) entries of idx: fold the points of each bucket by a binary tree
	   level 0: pairs of xVec[idx[]] -> S (a bucket with one point is the pair (idx, msmNone)), level >= 1: pairs of S -> S (in place),
	   the folded point of a bucket is copied to wk.tbl[k] (in the layout of the kernel) by wk.setBucket
	   (a bucket split by the chunk boundary gets two or more points: they are added by the Jacobi addition and converted back by wk.flushPending)
	   all the additions of a level are done by addAffineBatch (sharing one inversion per MCL_MSM_BATCH_SUB pairs)
	4. win (+)= tbl[0] + 2 tbl[1] + ... by mulVecReduceTableBatch if tblN >= MCL_MSM_REDUCE_MIN_B,
	   otherwise by the running sums of the Jacobi addition (tbl[k] is affine or zero, so addJacobi uses the Q.z = 1 formula)
	The number of additions is the same as mulVecUpdateTable (n - the number of non-empty buckets)
	and the batches do not degenerate even if all scalars are equal.
	base: xVec in the layout of the kernel wk.kn (xVec itself for the generic kernel)
	perm: the indexes of the n scalars which may have a non-zero digit in this window (see msmSortByBitSize), 0: all the n scalars
*/
template<class G>
void mulVecUpdateTableBatch(G& win, size_t tblN, size_t b, const void *base, const Unit *yVec, size_t yUnitSize, size_t next, size_t pos, const uint32_t *perm, size_t n, bool first, bool isTop, local::MsmBatchWork<G>& wk, const uint8_t *neg = 0)
{
	using namespace local;
	const size_t CHUNK = wk.chunk;
	const ec::MsmKernel& kn = wk.kn;
	const size_t ps = kn.pointSize;
	wk.clearTbl(tblN);
	uint32_t *off = wk.off;
	for (size_t k = 0; k <= tblN; k++) off[k] = 0;
	// off[k + 1] = the number of the scalars in the bucket k
	for (size_t i = 0; i < n; i++) {
		const uint32_t d = getSignedDigit(yVec + next * (perm ? perm[i] : i), yUnitSize, pos, b, isTop);
		wk.D[i] = d;
		if (d == msmNone) continue;
		const size_t k = d & msmIdxMask;
		assert(k < tblN);
		off[k + 1]++;
	}
	// the bucket does not depend on the sign, so the signs are applied after the count
	if (neg) msmApplySignVec(wk.D, neg, perm, n);
	for (size_t k = 0; k < tblN; k++) off[k + 1] += off[k];
	const size_t total = off[tblN];
	// scatter: idx[off[k] + j] = the j-th scalar of the bucket k
	// use off[k] as the write position, then restore it
	for (size_t i = 0; i < n; i++) {
		const uint32_t d = wk.D[i];
		if (d == msmNone) continue;
		const size_t k = d & msmIdxMask;
		wk.idx[off[k]++] = uint32_t(perm ? perm[i] : i) | (d & msmSign);
	}
	for (size_t k = tblN; k > 0; k--) off[k] = off[k - 1];
	off[0] = 0;
	// fold each chunk
	size_t k = 0; // the current bucket
	for (size_t e0 = 0; e0 < total; e0 += CHUNK) {
		const size_t e1 = (total - e0 < CHUNK) ? total : e0 + CHUNK;
		// level 0: the parts of this chunk are read from xVec via idx and written to S
		MsmPart *cur = wk.part[0];
		size_t partN = 0;
		size_t m = 0; // the number of pairs
		size_t outPos = 0;
		while (k < tblN && off[k] < e1) {
			const size_t start = off[k] > e0 ? off[k] : e0;
			const size_t end = off[k + 1] < e1 ? off[k + 1] : e1;
			if (end > start) {
				const size_t cnt = end - start;
				for (size_t j = 0; j + 1 < cnt; j += 2) {
					wk.ia[m] = wk.idx[start + j];
					wk.ib[m] = wk.idx[start + j + 1];
					m++;
				}
				if (cnt & 1) {
					// a single point (cnt == 1) is copied (with its sign) to S by the kernel
					wk.ia[m] = wk.idx[end - 1];
					wk.ib[m] = msmNone;
					m++;
				}
				cur[partN].k = uint32_t(k);
				cur[partN].start = uint32_t(outPos);
				cur[partN].cnt = uint32_t((cnt + 1) / 2);
				partN++;
				outPos += (cnt + 1) / 2;
			}
			if (off[k + 1] <= e1) {
				k++;
			} else {
				break;
			}
		}
		if (m == 0) continue;
		kn.addPairs(wk.S, base, wk.ia, wk.ib, m, wk.work);
		// level >= 1: fold S in place
		MsmPart *nxt = wk.part[1];
		while (partN > 0) {
			size_t nxtN = 0;
			size_t carryN = 0;
			m = 0;
			outPos = 0;
			for (size_t p = 0; p < partN; p++) {
				const size_t cnt = cur[p].cnt;
				const size_t start = cur[p].start;
				if (cnt == 1) {
					wk.setBucket(cur[p].k, (const char*)wk.S + ps * start);
					continue;
				}
				for (size_t j = 0; j + 1 < cnt; j += 2) {
					wk.ia[m] = uint32_t(start + j);
					wk.ib[m] = uint32_t(start + j + 1);
					m++;
				}
				if (cnt & 1) {
					// Save odd tails before the in-place additions.
					carryN++;
					assert(carryN <= CHUNK / 3);
					memcpy((char*)wk.S + ps * (CHUNK + CHUNK / 3 - carryN), (const char*)wk.S + ps * (start + cnt - 1), ps);
				}
				nxt[nxtN].k = cur[p].k;
				nxt[nxtN].start = uint32_t(outPos);
				nxt[nxtN].cnt = uint32_t((cnt + 1) / 2) | ((cnt & 1) ? msmSign : 0);
				nxtN++;
				outPos += (cnt + 1) / 2;
			}
			if (m > 0) kn.addPairs(wk.S, wk.S, wk.ia, wk.ib, m, wk.work);
			// Expand backwards so the compacted sums are not overwritten.
			for (size_t p = nxtN; p > 0; p--) {
				MsmPart& part = nxt[p - 1];
				const bool odd = (part.cnt & msmSign) != 0;
				part.cnt &= msmIdxMask;
				const size_t cnt = part.cnt - odd;
				m -= cnt;
				char *dst = (char*)wk.S + ps * part.start;
				if (part.start != m) memmove(dst, (const char*)wk.S + ps * m, ps * cnt);
				if (odd) {
					memcpy(dst + ps * cnt, (const char*)wk.S + ps * (CHUNK + CHUNK / 3 - carryN), ps);
					carryN--;
				}
			}
			MsmPart *t = cur; cur = nxt; nxt = t;
			partN = nxtN;
		}
	}
	wk.flushPending();
	if (tblN >= MCL_MSM_REDUCE_MIN_B) {
		mulVecReduceTableBatch(win, wk, tblN, first);
		return;
	}
	// the running sums of the Jacobi addition for a small table (see mulVecReduceTable; tbl[k] is read by kn.addToBucket)
	G sum;
	sum.clear();
	for (size_t i = 0; i < tblN; i++) {
		kn.addToBucket(&sum, wk.tbl, uint32_t(tblN - 1 - i));
		if (i == 0 && first) {
			win = sum;
		} else {
			win += sum;
		}
	}
}

namespace local {

#ifndef MCL_MSM_SMALL_SUM_PERCENT
	/*
		the SIMD kernel is not used if the additions of the windows of a few scalars (mulVecUpdateTableSmall) are this percentage or more of all the additions.
		measured on Xeon w9-3495X (BLS12-381, AVX-512, the generic kernel / the SIMD kernel in time):
		G2: 0.90 to 0.93 at 49 to 50 %, 1.01 at 46 %, 1.03 to 1.05 at 25 to 30 %. G1: 1.01 to 1.04 at 48 %, 0.98 at 46 %, 1.03 to 1.13 at 19 to 33 %
	*/
	#define MCL_MSM_SMALL_SUM_PERCENT 40
#endif
#ifndef MCL_MSM_SMALL_MAX_B
	// the max window size of the Jacobi addition for a window of a few scalars (mulVecUpdateTableSmall: 2^b G on the stack)
	#define MCL_MSM_SMALL_MAX_B 6
#endif

/*
	the window of a few (m < the threshold of the batch affine addition) scalars of the batch path:
	the points (in the layout of the kernel kn) are added to the Jacobi buckets by kn.addToBucket (no inversion, no sort)
	tblN <= 2^MCL_MSM_SMALL_MAX_B
*/
template<class G>
void mulVecUpdateTableSmall(G& win, size_t tblN, size_t b, const ec::MsmKernel& kn, const void *base, const Unit *yVec, size_t yUnitSize, size_t next, size_t pos, const uint32_t *perm, size_t m, bool isTop, const uint8_t *neg)
{
	G tbl[size_t(1) << MCL_MSM_SMALL_MAX_B];
	assert(tblN <= (size_t(1) << MCL_MSM_SMALL_MAX_B));
	for (size_t i = 0; i < tblN; i++) {
		tbl[i].clear();
	}
	for (size_t j = 0; j < m; j++) {
		const size_t i = perm ? perm[j] : j;
		const uint32_t d = msmApplySign(getSignedDigit(yVec + next * i, yUnitSize, pos, b, isTop), neg, i);
		if (d == msmNone) continue;
		const size_t k = d & msmIdxMask;
		assert(k < tblN);
		kn.addToBucket(&tbl[k], base, uint32_t(i) | (d & msmSign));
	}
	mulVecReduceTable(win, tbl, tblN, true);
}

template<class G>
struct mulVecUpdateTableBatchT {
	template<class W>
	static void call(G&, size_t, size_t, const void *, const Unit *, size_t, size_t, size_t, const uint32_t *, size_t, bool, bool, W&, const uint8_t *) {}
};
template<class Fp, class Fr>
struct mulVecUpdateTableBatchT<EcT<Fp, Fr> > {
	typedef EcT<Fp, Fr> G;
	static void call(G& win, size_t tblN, size_t b, const void *base, const Unit *yVec, size_t yUnitSize, size_t next, size_t pos, const uint32_t *perm, size_t n, bool first, bool isTop, MsmBatchWork<G>& wk, const uint8_t *neg)
	{
		if (n < msmBatchMinN(&wk.kn) && tblN <= (size_t(1) << MCL_MSM_SMALL_MAX_B)) {
			mulVecUpdateTableSmall(win, tblN, b, wk.kn, base, yVec, yUnitSize, next, pos, perm, n, isTop, neg);
			return;
		}
		mulVecUpdateTableBatch(win, tblN, b, base, yVec, yUnitSize, next, pos, perm, n, first, isTop, wk, neg);
	}
};

/*
	win = the sum of the window [pos, pos + b) of the bucket method (isTop: the top window, which has no carry out) of
	the m (split) scalars yVec[perm[j]] (yVec[j] if perm = 0) and the points xVec (generic) or base (the batch affine addition; the layout of wk->kn)
	neg: the signs of the scalars (see msmApplySign), 0 if none
*/
template<class G>
void msmWindow(G& win, size_t pos, size_t b, bool isTop, const G *xVec, const void *base, const Unit *yVec, size_t yUnitSize, size_t next, const uint32_t *perm, size_t m, bool useBatch, typename MsmBatch<G>::Work *wk, G *tbl, const uint8_t *neg = 0)
{
	if (m == 0) {
		win.clear();
		return;
	}
	const size_t tblN = size_t(1) << (isTop ? b : b - 1);
	if (useBatch) {
		mulVecUpdateTableBatchT<G>::call(win, tblN, b, base, yVec, yUnitSize, next, pos, perm, m, true, isTop, *wk, neg);
	} else {
		mulVecUpdateTable(win, tbl, tblN, b, xVec, yVec, yUnitSize, next, pos, perm, m, true, isTop, neg);
	}
}

/*
	the windows of the bucket method: the window w is [pos[w], pos[w] + b[w]) and the top window (w = winN - 1) ends at maxBit.
	m[w] = the number of the scalars whose bit size >= pos[w] (the others have no digit in the window w: the carry into pos[w]
	comes from the bit pos[w] - 1), so only the first m[w] scalars sorted by the bit size (msmSortByBitSize) are scanned.
	the window size is chosen by the cost model for m[w] scalars of the remaining bits, so a few large scalars in many small ones
	(e.g. a witness of zkSNARK: almost all are 0 or 1) are processed by small windows and the reduction of the buckets of each window
	does not depend on the number of the small scalars.
	b[w] is kept while m[w] does not decrease much, so it is the uniform window of the model if all the scalars have the same size.
*/
struct MsmSchedule {
	static const size_t maxBitSize = maxUnitSize * UnitBitSize;
	uint16_t pos[maxBitSize];
	uint8_t b[maxBitSize];
	uint32_t m[maxBitSize];
	size_t winN;
	size_t maxB;
	/*
		true if almost all the n scalars have a digit in almost all the windows (e.g. uniformly random scalars):
		then the windows scan all the scalars in the original order (perm = 0), which is a little faster than the sorted order
	*/
	// all the n scalars are scanned by all the windows (perm = 0)
	void setAll(size_t n)
	{
		for (size_t w = 0; w < winN; w++) m[w] = uint32_t(n);
	}
	/*
		total = the sum of m[w] (the number of the additions to the buckets) of all the windows,
		small = that of the windows processed by mulVecUpdateTableSmall of the batch path (m[w] < batchMinN and the table is small)
	*/
	void getSmallSum(uint64_t& small, uint64_t& total, size_t batchMinN) const
	{
		small = 0;
		total = 0;
		for (size_t w = 0; w < winN; w++) {
			total += m[w];
			const size_t tblBit = (w == winN - 1) ? b[w] : b[w] - 1;
			if (m[w] < batchMinN && tblBit <= MCL_MSM_SMALL_MAX_B) small += m[w];
		}
	}
	bool isDense(size_t n) const
	{
		uint64_t sum = 0;
		for (size_t w = 0; w < winN; w++) sum += m[w];
		return sum * 16 >= uint64_t(n) * winN * 15;
	}
	/*
		hist[k] = the number of the scalars of the bit size k (k <= maxBit)
		C: the number of the chunks of the parallel run (the window size is chosen for m / C scalars)
		bArg: the window size of the caller (0: the cost model), bLimit: the max window size (0: no limit)
	*/
	template<class G>
	void init(const uint32_t *hist, size_t maxBit, size_t C, size_t bArg, size_t bLimit, bool tryBatch, const ec::MsmKernel *kernel, size_t batchMinN, const G* = 0)
	{
		assert(0 < maxBit && maxBit <= maxBitSize);
		winN = 0;
		maxB = 0;
		size_t ge = 0; // the number of the scalars of the bit size >= max(pos, 1)
		for (size_t k = 1; k <= maxBit; k++) ge += hist[k];
		size_t p = 0;
		size_t prevM = 0;
		size_t curB = 0;
		while (p < maxBit) {
			const size_t rest = maxBit - p;
			const size_t mc = (ge + C - 1) / C;
			if (bArg) {
				curB = bArg;
			} else if (curB == 0 || (rest > curB && mc * 8 < prevM * 7)) {
				if (tryBatch && mc >= batchMinN) {
					if (kernel && kernel->getBucketSize) {
						curB = kernel->getBucketSize(mc, rest, sizeof(G));
					} else {
						curB = glvGetBucketSizeByCost(mc, rest, sizeof(G), msmCostParamBatch());
					}
				} else {
					curB = glvGetBucketSizeByCost(mc, rest, sizeof(G), msmCostParamGeneric());
					if (tryBatch && curB > MCL_MSM_SMALL_MAX_B) curB = MCL_MSM_SMALL_MAX_B;
				}
				prevM = mc;
			}
			if (bLimit && curB > bLimit) curB = bLimit;
			const size_t bw = curB < rest ? curB : rest;
			pos[winN] = uint16_t(p);
			b[winN] = uint8_t(bw);
			m[winN] = uint32_t(ge);
			winN++;
			if (bw > maxB) maxB = bw;
			// the scalars of the bit size < p + bw have no digit in the next window
			const size_t np = p + bw;
			for (size_t k = (p == 0 ? 1 : p); k < np; k++) ge -= hist[k];
			p = np;
		}
	}
};

/*
	the sort of the scalars by the bit size in two steps:
	1. msmSortByBitSize: bits[i] = the bit size of the scalar i, hist[k] = the number of the scalars of the bit size k
	2. msmMakePerm: perm = the indexes of the non-zero scalars sorted by the bit size in descending order (stable)
	(the first m[w] of perm are the scalars of the window w: see MsmSchedule. the step 2 is skipped if MsmSchedule::isDense)
	perm = 0: hist[maxBit] = n (all the scalars are scanned by all the windows)
	return the max bit size (<= maxBitSize, the bound of the caller)
*/
inline size_t msmSortByBitSize(uint32_t *perm, uint16_t *bits, uint32_t *hist, const Unit *yVec, size_t yUnitSize, size_t next, size_t n, size_t maxBitSize)
{
	for (size_t k = 0; k <= maxBitSize; k++) hist[k] = 0;
	if (perm == 0) {
		hist[maxBitSize] = uint32_t(n);
		return maxBitSize;
	}
	size_t maxBit = 0;
	for (size_t i = 0; i < n; i++) {
		const size_t bit = fp::getBitSize(yVec + next * i, yUnitSize);
		assert(bit <= maxBitSize);
		bits[i] = uint16_t(bit);
		hist[bit]++;
		if (bit > maxBit) maxBit = bit;
	}
	return maxBit;
}
// the second half of msmSortByBitSize: make perm from bits and hist
inline void msmMakePerm(uint32_t *perm, const uint16_t *bits, const uint32_t *hist, size_t n, size_t maxBit)
{
	// off[k] = the position of the first scalar of the bit size k in perm (k = maxBit first)
	uint32_t off[MsmSchedule::maxBitSize + 1];
	uint32_t sum = 0;
	for (size_t k = maxBit; k > 0; k--) {
		off[k] = sum;
		sum += hist[k];
	}
	for (size_t i = 0; i < n; i++) {
		const size_t bit = bits[i];
		if (bit) perm[off[bit]++] = uint32_t(i);
	}
}

/*
	the number of the chunks C and the window size b (by the cost model for the n / C scalars of a chunk) of the parallel mulVec (see mulVecCorePar):
	the C winN tasks of about (n / C + 2^b) additions each (the bucket additions and the reduction) are run in ceil(C winN / maxThreads) rounds,
	so C minimizes rounds (n / C + 2^b) among 1 <= C <= min(n / MCL_MSM_PAR_MIN_CHUNK, 4 maxThreads)
	(e.g. 2^17 scalars, 16 threads, 10 windows: C = 2 gives 20 tasks in 2 rounds, C = 3 gives 30 tasks in 2 rounds of smaller tasks)

	pcoreN performance cores, ecoreN efficiency cores (bint::getCoreNum, both are 0 if the cores are not distinguished) and maxThreads > pcoreN
	(r = MCL_MSM_PAR_SLOW_RATIO, slowN = min(maxThreads - pcoreN, ecoreN)):
	the model above takes all the threads as equally fast, so it prefers many small tasks that the efficiency cores can not pay for.
	Then the cost of each C is the smaller one of
	- all the threads: rounds (n / C + 2^b) maxThreads r / (pcoreN r + slowN)
	  (a thread has the speed (pcoreN + slowN / r) / maxThreads of a performance core because the threads move among the cores)
	  or msmParHybridRounds(C winN) (n / C + 2^b) if it is smaller and the task is short (n / C + 2^b <= MCL_MSM_PAR_SHORT_TASK):
	  the threads of short tasks stay on their cores and take the tasks one by one, so the efficiency cores can take
	  the remainder of the rounds of the performance cores (e.g. 44 tasks = 10 x 4 + 4 x 1 in 4 rounds)
	- only pcoreN threads: ceil(C winN / pcoreN) (n / C + 2^b)
	and useThreads is the number of the threads of the chosen one (maxThreads if the cores are not distinguished).
*/
/*
	the time to run T equal tasks taken one by one by pcoreN fast threads (1 for a task) and slowN slow threads (r for a task):
	a period of r consumes pcoreN r + slowN tasks, and the slow threads take the tasks of the last period if the fast ones do not take all of them at once
*/
inline uint64_t msmParHybridRounds(uint64_t T, size_t pcoreN, size_t slowN, size_t r)
{
	const uint64_t per = pcoreN * r + slowN;
	const uint64_t t = T / per * r;
	const uint64_t rem = T % per;
	if (rem == 0) return t;
	return rem <= pcoreN ? t + 1 : t + r;
}

template<class G>
size_t msmParChunks(size_t n, size_t maxThreads, size_t pcoreN, size_t ecoreN, size_t& b, size_t& useThreads, size_t bArg, size_t maxBitSize, bool tryBatch, const ec::MsmKernel *kernel, size_t batchMinN)
{
	const size_t r = MCL_MSM_PAR_SLOW_RATIO;
	const bool hybrid = r > 0 && 0 < pcoreN && pcoreN < maxThreads && ecoreN > 0;
	const size_t slowN = hybrid ? (maxThreads - pcoreN < ecoreN ? maxThreads - pcoreN : ecoreN) : 0;
	size_t bestUse = maxThreads;
	size_t maxC = n / MCL_MSM_PAR_MIN_CHUNK;
	if (tryBatch && maxC > n / batchMinN) maxC = n / batchMinN;
	if (maxC > 4 * maxThreads) maxC = 4 * maxThreads;
	if (maxC < 1) maxC = 1;
	size_t bestC = 1;
	size_t bestB = 0;
	uint64_t bestCost = uint64_t(-1);
	for (size_t C = 1; C <= maxC; C++) {
		const size_t nc = (n + C - 1) / C;
		size_t bC;
		if (bArg) {
			bC = bArg;
		} else if (tryBatch && kernel && kernel->getBucketSize) {
			bC = kernel->getBucketSize(nc, maxBitSize, sizeof(G));
		} else {
			bC = glvGetBucketSizeByCost(nc, maxBitSize, sizeof(G), tryBatch ? msmCostParamBatch() : msmCostParamGeneric());
		}
		const size_t winN = (maxBitSize + bC - 1) / bC;
		const uint64_t rounds = (C * winN + maxThreads - 1) / maxThreads;
		uint64_t cost = rounds * (nc + (size_t(1) << bC));
		size_t use = maxThreads;
		if (hybrid) {
			// both are multiplied by (pcoreN r + slowN) to compare them without a division
			const uint64_t w = nc + (size_t(1) << bC);
			const uint64_t d = pcoreN * r + slowN;
			uint64_t all = rounds * (maxThreads * r);
			if (w <= MCL_MSM_PAR_SHORT_TASK) {
				const uint64_t all2 = msmParHybridRounds(C * winN, pcoreN, slowN, r) * d;
				if (all2 < all) all = all2;
			}
			all *= w;
			const uint64_t fast = uint64_t((C * winN + pcoreN - 1) / pcoreN) * w * d;
			if (fast <= all) {
				cost = fast;
				use = pcoreN;
			} else {
				cost = all;
			}
		}
		if (cost < bestCost) {
			bestUse = use;
			bestCost = cost;
			bestC = C;
			bestB = bC;
		}
	}
	b = bestB;
	useThreads = bestUse;
	return bestC;
}

/*
	the max number of the threads of the parallel mulVec of n (split) scalars (see MCL_MSM_PAR_SMALL_MAX_THREAD)
*/
inline size_t msmParMaxThreads(size_t n, size_t maxThreads)
{
#if MCL_MSM_PAR_SMALL_MAX_THREAD > 0
	size_t t = n / MCL_MSM_PAR_THREAD_WORK;
	if (t < MCL_MSM_PAR_SMALL_MAX_THREAD) t = MCL_MSM_PAR_SMALL_MAX_THREAD;
	if (maxThreads > t) maxThreads = t;
#else
	(void)n;
#endif
	return maxThreads;
}

/*
	run the n tasks by at most maxThreads threads of par:
	if maxThreads < par.maxThreads, then the tasks are grouped into m = min(maxThreads, n) consecutive ranges and
	par runs the m ranges (the range j is task(begin, end, j, arg), so tid < m), which wakes at most m threads.
	otherwise the same as par.run
*/
struct MsmParLimit {
	ec::ParallelForTask task;
	void *arg;
	size_t n;
	size_t m;
	static void rangeTask(size_t begin, size_t end, size_t, void *arg)
	{
		const MsmParLimit& c = *(const MsmParLimit*)arg;
		assert(begin < end && end <= c.m);
		if (end > c.m) return; // the parallel-for violates the contract (the tasks are left undone and the caller detects it)
		for (size_t j = begin; j < end; j++) {
			const size_t b = c.n * j / c.m;
			const size_t e = c.n * (j + 1) / c.m;
			if (b < e) c.task(b, e, j, c.arg);
		}
	}
};

inline void msmParRun(const ec::ParallelFor& par, ec::ParallelForTask task, void *arg, size_t n, size_t maxThreads)
{
	if (maxThreads >= par.maxThreads || n == 0) {
		par.run(task, arg, n);
		return;
	}
	MsmParLimit c;
	c.task = task;
	c.arg = arg;
	c.n = n;
	c.m = maxThreads < n ? maxThreads : n;
	par.run(MsmParLimit::rangeTask, &c, c.m);
}

/*
	the context of the parallel mulVec: the tasks are (chunk c, window w) with the index i = c winN + w
	(the windows of a chunk are consecutive, so the points of the chunk stay in the cache of the thread)
*/
template<class G>
struct MsmParCtx {
	typedef typename MsmBatch<G>::Work Work;
	// the work of a thread (set by the thread at its first task from its region of the work buffer workBuf of the slot)
	struct ThreadWork {
		Work wk;
		G *tbl; // the bucket table of the generic path
		bool ready;
		bool ok;
		ThreadWork() : tbl(0), ready(false), ok(false) {}
	};
	size_t n; // the number of the (split) scalars
	size_t C; // the number of the chunks
	size_t winN;
	MsmSchedule sched; // the windows (the window size is chosen for the scalars of a chunk)
	size_t maxBitSize; // the upper bound of the bit size of the scalars
	uint32_t *perm; // [n] the indexes (in the chunk) of the scalars of each chunk sorted by the bit size (see msmSortByBitSize)
	uint16_t *bits; // [n] the work of msmSortByBitSize
	uint32_t *cnt; // [C * (maxBitSize + 2)] cnt[c * (maxBitSize + 2) + k] = the number of the scalars of the chunk c whose bit size >= k
	size_t tblN; // 2^b (b = the max window size)
	size_t yUnitSize;
	size_t next;
	G *xVec; // normalized in place if doNormalize
	bool doNormalize;
	const void *base; // the points in the layout of the kernel (0: xVec)
	void *baseW; // the buffer of base converted by cvtBase (0 if base is given or the generic kernel)
	size_t pointSize;
	const Unit *yVec;
	const uint8_t *neg; // [n] the signs of the scalars (0 if none), see msmApplySign
	bool useBatch;
	const ec::MsmKernel *kernel;
	G *res; // [C winN] the sum of each task
	ThreadWork *works; // [workN]
	size_t workN;
	char *workBuf; // [workN * workBytes] the work buffer (the slot): the thread tid uses [tid * workBytes, (tid + 1) * workBytes)
	size_t workBytes; // the byte size of the work of a thread (a multiple of 64)
	uint8_t *ok; // [C winN] 1 if the task is done
	uint8_t *prepared; // [C] the number of times the chunk is prepared
	bool dense; // all the scalars of the chunk are scanned in the original order by all the windows (see MsmSchedule::isDense)
	size_t chunkBegin(size_t c) const { return n * c / C; }
	// normalize and convert the chunks of the points, and sort the scalars of the chunks by the bit size
	static void prepareTask(size_t begin, size_t end, size_t, void *arg)
	{
		MsmParCtx& ctx = *(MsmParCtx*)arg;
		assert(begin < end && end <= ctx.C);
		if (begin >= end || end > ctx.C) return; // the parallel-for violates the contract (detected by prepared[], then the caller runs the sequential one)
		uint32_t hist[MsmSchedule::maxBitSize + 1];
		const size_t K = ctx.maxBitSize + 2;
		for (size_t c = begin; c < end; c++) {
			ctx.prepared[c]++;
			const size_t off = ctx.chunkBegin(c);
			const size_t nc = ctx.chunkBegin(c + 1) - off;
			if (ctx.doNormalize) G::normalizeVec(ctx.xVec + off, ctx.xVec + off, nc);
			if (ctx.baseW) ctx.kernel->cvtBase((char*)ctx.baseW + off * ctx.pointSize, ctx.xVec + off, nc);
			const size_t maxBit = msmSortByBitSize(ctx.perm + off, ctx.bits + off, hist, ctx.yVec + off * ctx.next, ctx.yUnitSize, ctx.next, nc, ctx.maxBitSize);
			// perm is not used if dense, but the scatter of the chunk is cheap in its thread (the scalars are in the cache)
			msmMakePerm(ctx.perm + off, ctx.bits + off, hist, nc, maxBit);
			uint32_t *cnt = ctx.cnt + c * K;
			uint32_t sum = 0;
			cnt[ctx.maxBitSize + 1] = 0;
			for (size_t k = ctx.maxBitSize; k > 0; k--) {
				sum += hist[k];
				cnt[k] = sum;
			}
			cnt[0] = sum;
		}
	}
	static void windowTask(size_t begin, size_t end, size_t tid, void *arg)
	{
		MsmParCtx& ctx = *(MsmParCtx*)arg;
		const size_t numTasks = ctx.C * ctx.winN;
		assert(tid < ctx.workN && begin < end && end <= numTasks);
		if (tid >= ctx.workN || begin >= end || end > numTasks) return; // the parallel-for violates the contract: the tasks are left undone (ok = 0, then the caller runs the sequential one)
		ThreadWork& tw = ctx.works[tid];
		if (!tw.ready) {
			tw.ready = true;
			const size_t nMax = (ctx.n + ctx.C - 1) / ctx.C;
			void *buf = ctx.workBuf + tid * ctx.workBytes;
			if (ctx.useBatch) {
				// the size is at most workBytes (the same parameters as the caller computed)
				tw.ok = tw.wk.prepare(nMax, ctx.tblN, ctx.kernel, true) > 0;
				if (tw.ok) tw.wk.setBuf(buf);
			} else {
				tw.tbl = (G*)buf;
				tw.ok = true;
			}
		}
		if (!tw.ok) return;
		for (size_t i = begin; i < end; i++) {
			const size_t c = i / ctx.winN;
			const size_t w = i % ctx.winN;
			const size_t off = ctx.chunkBegin(c);
			const size_t nc = ctx.chunkBegin(c + 1) - off;
			const void *base = ctx.base ? (const char*)ctx.base + off * ctx.pointSize : 0;
			const G *xVec = ctx.xVec ? ctx.xVec + off : 0; // xVec = 0 if the caller gives base
			// the scalars of the chunk which may have a digit in the window: the bit size >= pos (see MsmSchedule)
			const size_t pos = ctx.sched.pos[w];
			const size_t m = ctx.dense ? nc : ctx.cnt[c * (ctx.maxBitSize + 2) + (pos ? pos : 1)];
			assert(m <= nc);
			msmWindow(ctx.res[i], pos, ctx.sched.b[w], w == ctx.winN - 1, xVec, base, ctx.yVec + off * ctx.next, ctx.yUnitSize, ctx.next, ctx.dense ? (const uint32_t*)0 : ctx.perm + off, m, ctx.useBatch, &tw.wk, tw.tbl, ctx.neg ? ctx.neg + off : 0);
			ctx.ok[i] = 1;
		}
	}
};

/*
	the parallel version of mulVecCore by the parallel-for par (ec::ParallelFor) of min(par.maxThreads, msmParMaxThreads(n)) threads:
	the points are split into C chunks and the (chunk, window) pairs are the tasks (each thread has its own bucket table and work),
	then z = sum_w 2^(b w) sum_c res[c][w].
	return n if done, 0 if not (the memory allocation fails or the tasks are too few: then the caller runs the sequential one)
	slot: the buffers of the call (PAR: the context, WORK: the works of the threads), kept after the call (see msm_slot.hpp)
*/
template<class G>
size_t mulVecCorePar(G& z, G *xVec, const Unit *yVec, size_t yUnitSize, size_t next, size_t n, size_t bArg, bool doNormalize, size_t maxBitSize, const void *baseArg, const ec::MsmKernel *kernel, bool tryBatch, size_t batchMinN, const ec::ParallelFor& par, const MsmSlotHolder& slot, const uint8_t *neg)
{
	typedef MsmParCtx<G> Ctx;
	// a small mulVec does not wake all the threads
	const size_t maxThreads = msmParMaxThreads(n, par.maxThreads);
	if (maxThreads <= 1) return 0;
	typedef typename Ctx::ThreadWork ThreadWork;
	Ctx ctx;
	size_t bUniform = 0;
	size_t useThreads = maxThreads; // the number of the threads of the window tasks (<= maxThreads)
	const bint::CoreNum coreNum = bint::getCoreNum();
	ctx.C = msmParChunks<G>(n, maxThreads, coreNum.pcoreN, coreNum.ecoreN, bUniform, useThreads, bArg, maxBitSize, tryBatch, kernel, batchMinN);
	if (bUniform == 0 || ctx.C * ((maxBitSize + bUniform - 1) / bUniform) < 2) return 0;
	if (maxBitSize > MsmSchedule::maxBitSize || n >= msmIdxMask) return 0;
	// the windows are made after the sort of the scalars (prepareTask), so the buffers are taken for the max number of the windows
	const size_t maxWinN = bArg ? (maxBitSize + bArg - 1) / bArg : maxBitSize;
	const size_t maxTasks = ctx.C * maxWinN;
	ctx.n = n;
	ctx.maxBitSize = maxBitSize;
	ctx.yUnitSize = yUnitSize;
	ctx.next = next;
	ctx.xVec = xVec;
	ctx.doNormalize = doNormalize;
	ctx.yVec = yVec;
	ctx.neg = neg;
	ctx.useBatch = tryBatch;
	ctx.kernel = kernel;
	ctx.pointSize = (tryBatch && kernel) ? kernel->pointSize : sizeof(G);
	const bool needCvt = tryBatch && kernel && kernel->cvtBase && baseArg == 0;
	const size_t align = 64;
	const size_t baseBytes = needCvt ? (ctx.pointSize * n + align - 1) / align * align : 0;
	const size_t permBytes = ((sizeof(uint32_t) + sizeof(uint16_t)) * n + align - 1) / align * align;
	const size_t cntBytes = (sizeof(uint32_t) * ctx.C * (maxBitSize + 2) + align - 1) / align * align;
	const size_t maxWorkN = maxThreads < maxTasks ? maxThreads : maxTasks;
	const size_t worksBytes = (sizeof(ThreadWork) * maxWorkN + align - 1) / align * align;
	const size_t flagBytes = (ctx.C + maxTasks + align - 1) / align * align;
	// res is the last (only the part of the actual windows is touched)
	void *bp = slot.get(MsmSlot::PAR, align + baseBytes + permBytes + cntBytes + worksBytes + flagBytes + sizeof(G) * maxTasks);
	if (bp == 0) return 0;
	char *p = (char*)(((uintptr_t)bp + align - 1) & ~(uintptr_t)(align - 1));
	ctx.baseW = needCvt ? p : 0; p += baseBytes;
	ctx.perm = alignedCast<uint32_t>(p);
	ctx.bits = (uint16_t*)(ctx.perm + n); p += permBytes;
	ctx.cnt = alignedCast<uint32_t>(p); p += cntBytes;
	ctx.works = alignedCast<ThreadWork>(p); p += worksBytes;
	ctx.prepared = (uint8_t*)p;
	ctx.ok = ctx.prepared + ctx.C; p += flagBytes;
	ctx.res = alignedCast<G>(p);
	ctx.base = baseArg ? baseArg : needCvt ? ctx.baseW : tryBatch ? (const void*)xVec : 0;
	memset(ctx.prepared, 0, ctx.C);
	msmParRun(par, Ctx::prepareTask, &ctx, ctx.C, maxThreads);
	for (size_t c = 0; c < ctx.C; c++) {
		if (ctx.prepared[c] != 1) return 0;
	}
	// the histogram of all the chunks and the windows
	{
		uint32_t hist[MsmSchedule::maxBitSize + 1];
		const size_t K = maxBitSize + 2;
		size_t maxBit = 0;
		hist[0] = 0;
		for (size_t k = 1; k <= maxBitSize; k++) {
			uint32_t sum = 0;
			for (size_t c = 0; c < ctx.C; c++) sum += ctx.cnt[c * K + k] - ctx.cnt[c * K + k + 1];
			hist[k] = sum;
			if (sum) maxBit = k;
		}
		if (maxBit == 0) {
			z.clear();
			return n;
		}
		ctx.sched.template init<G>(hist, maxBit, ctx.C, bArg, 0, tryBatch, kernel, batchMinN);
	}
	ctx.dense = ctx.sched.isDense(n);
	ctx.winN = ctx.sched.winN;
	ctx.tblN = size_t(1) << ctx.sched.maxB;
	const size_t numTasks = ctx.C * ctx.winN;
	assert(numTasks <= maxTasks);
	if (numTasks < 2) return 0;
	ctx.workN = useThreads < numTasks ? useThreads : numTasks;
	// the work of a thread: the work of the batch affine addition or the bucket table of the generic path (the same parameters as windowTask)
	{
		const size_t nMax = (n + ctx.C - 1) / ctx.C;
		size_t bytes;
		if (tryBatch) {
			typename Ctx::Work wk;
			bytes = wk.prepare(nMax, ctx.tblN, kernel, true);
			if (bytes == 0) return 0;
		} else {
			bytes = sizeof(G) * ctx.tblN;
		}
		ctx.workBytes = (bytes + align - 1) / align * align;
	}
	ctx.workBuf = (char*)slot.get(MsmSlot::WORK, align + ctx.workBytes * ctx.workN);
	if (ctx.workBuf == 0) return 0;
	ctx.workBuf = (char*)(((uintptr_t)ctx.workBuf + align - 1) & ~(uintptr_t)(align - 1));
	memset(ctx.ok, 0, numTasks);
	for (size_t i = 0; i < ctx.workN; i++) new(&ctx.works[i]) ThreadWork();
	msmParRun(par, Ctx::windowTask, &ctx, numTasks, useThreads);
	bool ok = true;
	for (size_t i = 0; i < numTasks; i++) {
		if (!ctx.ok[i]) {
			ok = false;
			break;
		}
	}
	if (ok) {
		// z = sum_w 2^pos[w] sum_c res[c winN + w]
		for (size_t w = ctx.winN; w > 0; w--) {
			if (w < ctx.winN) {
				for (size_t i = 0; i < ctx.sched.b[w - 1]; i++) G::dbl(z, z);
			}
			for (size_t c = 0; c < ctx.C; c++) {
				const G& r = ctx.res[c * ctx.winN + w - 1];
				if (w == ctx.winN && c == 0) {
					z = r;
				} else {
					z += r;
				}
			}
		}
	}
	for (size_t i = 0; i < ctx.workN; i++) ctx.works[i].~ThreadWork();
	return ok ? n : 0;
}

} // mcl::ec::local

/*
	z = sum_{i=0}^{n-1} xVec[i] * yVec[i]
	yVec[i] means yVec[i*next:(i+1)*next+yUnitSize]
	return numbers of done, which may be smaller than n if malloc fails
	@note xVec may be normlized
	fast for n >= MCL_MSM_MIN_SPLIT_N
	maxBitSize: the max bit size of yVec[i] (yUnitSize * UnitBitSize if 0)
	baseArg: xVec converted to the layout of the SIMD kernel by the caller (then xVec is not used, the batch affine addition with the kernel is required
	and 0 is returned if its work buffer can not be allocated)
	slotArg: the slot of the kept work buffers of the outer call (mulVecGLVlargeCore), 0 to take one here (see msm_slot.hpp)
	neg: the signs of the scalars (neg[i] = 1: the i-th scalar is -yVec[i], otherwise 0), 0 if all the scalars are non-negative
*/
template<class G>
size_t mulVecCore(G& z, G *xVec, const Unit *yVec, size_t yUnitSize, size_t next, size_t n, size_t b, bool doNormalize, const ec::ParallelFor& par, size_t maxBitSize = 0, const void *baseArg = 0, local::MsmSlot *slotArg = 0, const uint8_t *neg = 0)
{
	if (n == 0) {
		z.clear();
		return 0;
	}
	if (n == 1) {
		G::mulArray(z, xVec[0], yVec, yUnitSize);
		if (neg && neg[0]) G::neg(z, z);
		return 1;
	}
	if (maxBitSize == 0) maxBitSize = sizeof(Unit) * yUnitSize * 8;

	size_t tblN; // 2^b (b = the max window size)
	G *tbl = 0;
	// the SIMD kernel of the batch affine addition (0: the generic one), which may have its own cost model of the window size
	// (baseArg is already in the layout of the SIMD kernel, so the bit size is not checked)
	const ec::MsmKernel *kernel = baseArg ? local::MsmBatch<G>::getKernel(n) : local::MsmBatch<G>::getKernel(n, maxBitSize);
	// the batch affine addition is used for n >= batchMinN if wk.init succeeds (see below)
	size_t batchMinN = local::msmBatchMinN(kernel);
	assert(baseArg == 0 || (kernel && n >= batchMinN));
	bool tryBatch = local::MsmBatch<G>::enabled && n >= batchMinN;
	const size_t bArg = b;

	// the slot of the kept work buffers (taken here if the caller does not give one)
	local::MsmSlotHolder slot(slotArg);

	// the parallel version if par is parallel and n is large enough
	if (par.isParallel() && n >= MCL_MSM_PAR_MIN_N) {
		const size_t done = local::mulVecCorePar<G>(z, xVec, yVec, yUnitSize, next, n, bArg, doNormalize, maxBitSize, baseArg, kernel, tryBatch, batchMinN, par, slot, neg);
		if (done) return done;
	}

	/*
		sort the scalars by the bit size and make the windows (see MsmSchedule)
		perm is on the stack for small n, otherwise in the kept buffer (PAR is not used by the sequential run). perm = 0 (all the scalars are scanned) if malloc fails
	*/
	assert(maxBitSize <= local::MsmSchedule::maxBitSize);
	uint32_t hist[local::MsmSchedule::maxBitSize + 1];
	uint32_t *perm = 0;
	uint16_t *bits = 0;
	const size_t permBytes = (sizeof(uint32_t) + sizeof(uint16_t)) * n;
	if (n <= MCL_MAX_N_TO_USE_STACK_FOR_MUL_VEC) {
		perm = (uint32_t*)CYBOZU_ALLOCA(permBytes);
	} else if (n < local::msmIdxMask) {
		perm = (uint32_t*)slot.get(local::MsmSlot::PAR, permBytes);
	}
	if (perm) bits = (uint16_t*)(perm + n);
	maxBitSize = local::msmSortByBitSize(perm, bits, hist, yVec, yUnitSize, next, n, maxBitSize);
	if (maxBitSize == 0) {
		z.clear();
		return n;
	}
	local::MsmSchedule sched;
	sched.template init<G>(hist, maxBitSize, 1, bArg, 0, tryBatch, kernel, batchMinN);
	/*
		a window scans only the scalars which have a digit in it, and the batch affine addition is not used if they are less than batchMinN
		(e.g. many zero scalars, or the upper windows of the scalars of various bit sizes).
		then the points in the layout of the SIMD kernel are converted back for each addition to a bucket (addToBucket),
		so the generic kernel is used if such additions are MCL_MSM_SMALL_SUM_PERCENT % or more of all (all the scalars are counted if perm = 0)
	*/
	if (baseArg == 0 && tryBatch && kernel != local::MsmBatch<G>::getGenericKernel(n)) {
		uint64_t small, total;
		sched.getSmallSum(small, total, batchMinN);
		if (small * 100 >= total * MCL_MSM_SMALL_SUM_PERCENT) {
			kernel = local::MsmBatch<G>::getGenericKernel(n);
			batchMinN = local::msmBatchMinN(kernel);
			tryBatch = n >= batchMinN;
			sched.template init<G>(hist, maxBitSize, 1, bArg, 0, tryBatch, kernel, batchMinN);
		}
	}
	if (perm) {
		if (sched.isDense(n)) {
			perm = 0;
			sched.setAll(n);
		} else {
			local::msmMakePerm(perm, bits, hist, n, maxBitSize);
		}
	}

	tblN = size_t(1) << sched.maxB;
	// the batch affine addition has its own bucket table (wk.tbl in the layout of the kernel), so tbl is allocated only for the generic path
	typename local::MsmBatch<G>::Work wk;
	// the buffer and the function to convert xVec (0 if the batch affine addition is not used or the kernel uses the layout of G)
	void *cvtBuf = 0;
	void (*cvtBase)(void *, const void *, size_t) = 0;
	bool useBatch = false;
	if (local::MsmBatch<G>::enabled && n >= batchMinN) {
		const size_t bytes = wk.prepare(n, tblN, kernel, baseArg != 0);
		void *bp = bytes ? slot.get(local::MsmSlot::WORK, bytes) : 0;
		if (bp) {
			wk.setBuf(bp);
			cvtBuf = wk.base;
			cvtBase = wk.kn.cvtBase;
			useBatch = true;
		}
	}
	if (baseArg && !useBatch) return 0; // the caller gives only the converted points
	if (!useBatch) {
		// the table is put on the stack if n and the table are small (b of the argument may be large even if n is small)
		const bool useStack = n <= MCL_MAX_N_TO_USE_STACK_FOR_MUL_VEC && sizeof(G) * tblN <= MCL_MSM_MAX_STACK_TBL_BYTE;
		(void)useStack;
#ifndef MCL_DONT_USE_MALLOC
		// if n or the table is large then try to use the kept buffer (malloc)
		if (!useStack) tbl = (G*)slot.get(local::MsmSlot::WORK, sizeof(G) * tblN);
#endif
		if (tbl == 0) {
			// n is small or malloc fails so use stack
			if (n > MCL_MAX_N_TO_USE_STACK_FOR_MUL_VEC) {
				n = MCL_MAX_N_TO_USE_STACK_FOR_MUL_VEC;
				maxBitSize = local::msmSortByBitSize(perm, bits, hist, yVec, yUnitSize, next, n, maxBitSize);
				if (maxBitSize == 0) {
					z.clear();
					return n;
				}
				if (perm) local::msmMakePerm(perm, bits, hist, n, maxBitSize);
			}
			// the windows for the (reduced) n by the generic model (the batch affine addition is not used), whose tables fit in the stack
			size_t bLimit = 2;
			while (bLimit < 16 && (sizeof(G) << (bLimit + 1)) <= MCL_MSM_MAX_STACK_TBL_BYTE) bLimit++;
			sched.template init<G>(hist, maxBitSize, 1, bArg, bLimit, false, kernel, batchMinN);
			if (perm == 0) sched.setAll(n);
			tblN = size_t(1) << sched.maxB;
			tbl = (G*)CYBOZU_ALLOCA(sizeof(G) * tblN);
		}
	}

	// about 10% faster
	if (doNormalize) G::normalizeVec(xVec, xVec, n);

	// the batch affine addition requires affine (or zero) xVec, which is guaranteed by normalizeVec of the caller
	const void *base = baseArg ? baseArg : xVec; // xVec in the layout of the kernel (converted once and shared by all the windows)
	if (cvtBuf) {
		cvtBase(cvtBuf, xVec, n);
		base = cvtBuf;
	}
	// z = sum_w 2^pos[w] win[w] from the top window
	const size_t winN = sched.winN;
	local::msmWindow(z, sched.pos[winN - 1], sched.b[winN - 1], true, xVec, base, yVec, yUnitSize, next, perm, sched.m[winN - 1], useBatch, &wk, tbl, neg);
	for (size_t w = winN - 1; w > 0; w--) {
		for (size_t i = 0; i < sched.b[w - 1]; i++) {
			G::dbl(z, z);
		}
		G t;
		local::msmWindow(t, sched.pos[w - 1], sched.b[w - 1], false, xVec, base, yVec, yUnitSize, next, perm, sched.m[w - 1], useBatch, &wk, tbl, neg);
		z += t;
	}
	return n;
}
template<class G>
void mulVecLong(G& z, G *xVec, const Unit *yVec, size_t yUnitSize, size_t next, size_t n, size_t b, bool doNormalize, const ec::ParallelFor& par, size_t maxBitSize = 0, local::MsmSlot *slot = 0, const uint8_t *neg = 0)
{
	size_t done = mulVecCore(z, xVec, yVec, yUnitSize, next, n, b, doNormalize, par, maxBitSize, 0, slot, neg);
	if (done == n) return;
	do {
		xVec += done;
		yVec += next * done;
		if (neg) neg += done;
		n -= done;
		G t;
		done = mulVecCore(t, xVec, yVec, yUnitSize, next, n, b, doNormalize, par, maxBitSize, 0, slot, neg);
		z += t;
	} while (done < n);
}

/*
	z = sum_{i<n} yVec[i] xVec[i] for the 64-bit integers yVec[i] (int64_t if isSigned, otherwise uint64_t): EcT::mulVecInt
	return false if malloc fails (then the caller uses the generic one)
	The scalars are not split by GLV: the bucket method (mulVecCore) runs on the n points and the absolute values (at most 64 bits),
	and the sign of yVec[i] is put on its digits. So the scalars are not converted to Fr and the points do not depend on them.
	The windows are made for the max bit size of |yVec[i]|, and the scalars are sorted by the bit size (see MsmSchedule).
*/
template<class G>
bool mulVecIntT(G& z, const G *xVec, const uint64_t *yVec, size_t n, bool isSigned, const ec::ParallelFor& par)
{
	if (n == 0) {
		z.clear();
		return true;
	}
	const size_t unitN = sizeof(uint64_t) / sizeof(Unit); // 1 or 2
	// the or of all the values (the max bit size if none is negative)
	uint64_t orV = 0;
	for (size_t i = 0; i < n; i++) orV |= yVec[i];
	const bool hasNeg = isSigned && (orV >> 63) != 0;
	// an array of uint64_t is an array of Unit except for the 32-bit Unit on a big endian CPU
#if (MCL_SIZEOF_UNIT == 8) || (CYBOZU_ENDIAN == CYBOZU_ENDIAN_LITTLE)
	const bool copyY = hasNeg;
#else
	const bool copyY = true;
#endif
	// the batch affine addition requires affine (or zero) points
	const bool normalized = local::MsmBatch<G>::isNormalizedVec(xVec, n);
	const size_t align = 64;
	const size_t yBytes = copyY ? (sizeof(uint64_t) * n + align - 1) / align * align : 0;
	const size_t negBytes = hasNeg ? (n + align - 1) / align * align : 0;
	const size_t xBytes = normalized ? 0 : sizeof(G) * n;
	local::MsmSlotHolder slot(0);
	const Unit *yp = (const Unit*)yVec;
	const uint8_t *neg = 0;
	G *xp = const_cast<G*>(xVec); // not modified (doNormalize = false)
	if (yBytes + negBytes + xBytes > 0) {
		void *bp = slot.get(local::MsmSlot::OUTER, align + yBytes + negBytes + xBytes);
		if (bp == 0) return false;
		char *p = (char*)(((uintptr_t)bp + align - 1) & ~(uintptr_t)(align - 1));
		Unit *yw = local::alignedCast<Unit>(p); p += yBytes;
		uint8_t *nw = (uint8_t*)p; p += negBytes;
		if (copyY) {
			orV = 0;
			for (size_t i = 0; i < n; i++) {
				uint64_t v = yVec[i];
				const bool isNeg = hasNeg && (v >> 63) != 0;
				if (isNeg) v = uint64_t(0) - v; // |INT64_MIN| = 2^63 is kept
				if (hasNeg) nw[i] = isNeg ? 1 : 0;
				orV |= v;
#if MCL_SIZEOF_UNIT == 8
				yw[i] = v;
#else
				yw[i * 2] = Unit(v);
				yw[i * 2 + 1] = Unit(v >> 32);
#endif
			}
			yp = yw;
			if (hasNeg) neg = nw;
		}
		if (!normalized) {
			xp = local::alignedCast<G>(p);
			G::normalizeVec(xp, xVec, n);
		}
	}
	if (orV == 0) {
		z.clear();
		return true;
	}
	size_t maxBitSize = 64;
	while ((orV >> (maxBitSize - 1)) == 0) maxBitSize--;
	const size_t yUnitSize = (maxBitSize + UnitBitSize - 1) / UnitBitSize;
	mulVecLong(z, xp, yp, yUnitSize, unitN, n, 0, false, par, maxBitSize, slot.s, neg);
	return true;
}

namespace local {

// the fixed-width split of GLV1T (0 if not available), see GLV1T::splitRaw
typedef uint32_t (*SplitRawFunc)(Unit *a, Unit *b, const Unit *x);
inline SplitRawFunc getSplitRaw(const void *) { return 0; }
template<class Ec>
SplitRawFunc getSplitRaw(const GLV1T<Ec> *) { return GLV1T<Ec>::splitRaw; }

/*
	y = min(y, r - y) for y < r of n units (the smaller absolute value of the residue class). return true if r - y is taken (then the sign of y is negative)
	so a small negative scalar such as -1 is as cheap as the positive one
	(without this, -1 is split into two scalars of the full size by splitRawBLS12 because its a and b are non-negative)
*/
inline bool msmFoldSign(Unit *y, const Unit *r, size_t n)
{
	Unit t[maxUnitSize];
	bint::subN(t, r, y, n);
	if (!bint::cmpLtN(t, y, n)) return false;
	for (size_t i = 0; i < n; i++) y[i] = t[i];
	return true;
}

/*
	ya = |a|, yb = |b| of the split y = a + b lambda by splitRaw (zero-padded to next units), updates maxBitSize and
	returns the sign bits (1: a < 0, 2: b < 0) and the zero bits (msmZeroA: a = 0, msmZeroB: b = 0, then the point is not used)
	y is folded to min(y, r - y) (y is modified), and y < 2^64 is not split (a = y, b = 0)
*/
inline uint32_t msmSplitRaw(Unit *ya, Unit *yb, Unit *y, size_t next, SplitRawFunc splitRaw, size_t& maxBitSize, const Unit *r)
{
	const size_t rawN = MCL_GLV_RAW_BIT / UnitBitSize; // the size of a, b of splitRaw
	const size_t smallN = 64 / UnitBitSize;
	assert(next >= rawN);
	const uint32_t sign = msmFoldSign(y, r, next) ? 3 : 0;
	uint32_t neg;
	if (bint::getRealSize(y, next) <= smallN) {
		for (size_t k = 0; k < smallN; k++) ya[k] = y[k];
		for (size_t k = smallN; k < next; k++) ya[k] = 0;
		for (size_t k = 0; k < next; k++) yb[k] = 0;
		neg = sign & 1;
	} else {
		neg = splitRaw(ya, yb, y) ^ sign;
		for (size_t k = rawN; k < next; k++) {
			ya[k] = 0;
			yb[k] = 0;
		}
	}
	size_t bitSize = fp::getBitSize(ya, rawN);
	if (bitSize > maxBitSize) maxBitSize = bitSize;
	if (bitSize == 0) neg |= msmZeroA;
	bitSize = fp::getBitSize(yb, rawN);
	if (bitSize > maxBitSize) maxBitSize = bitSize;
	if (bitSize == 0) neg |= msmZeroB;
	return neg;
}

/*
	the GLV split of the scalars by splitRaw in C chunks (the tasks of the parallel-for of mulVecGLVlarge; C = 1: sequential)
	fused (neg != 0): neg[i] = the signs and the split scalars of the chunk c = [off, off + nc) are yp[2 off + j] (a) and yp[2 off + nc + j] (b)
	  (the same layout as cvtBaseGLV of the chunk, so the chunks are converted independently)
	generic (neg = 0): yp[i] = |a|, yp[n + i] = |b| and tbl[i], tbl[n + i] are negated by the signs
*/
/*
	the contract of the parallel-for for the chunk tasks of mulVecGLVlarge: [begin, end) is a part of [0, C) and each chunk is done exactly once.
	a violation is an assert, and the caller detects it by done[c] (the number of times the chunk c is processed) and runs the sequential one.
*/
inline bool msmChunkRangeOk(size_t begin, size_t end, size_t C)
{
	assert(begin < end && end <= C);
	return begin < end && end <= C;
}
inline bool msmChunksDoneOnce(const uint8_t *done, size_t C)
{
	for (size_t c = 0; c < C; c++) {
		if (done[c] != 1) return false;
	}
	return true;
}

template<class G>
struct MsmSplitCtx {
	typedef typename G::Fr F;
	fp::getUnitAtType getUnitAt;
	const void *yVec;
	size_t n;
	size_t next;
	size_t C;
	SplitRawFunc splitRaw;
	Unit *yp;
	uint8_t *neg;
	G *tbl;
	size_t *maxBit; // [C] the max bit size of the split scalars of each chunk
	size_t *nonZeroN; // [C] the number of the non-zero split scalars of each chunk (0: not counted)
	uint8_t *done; // [C]
	const Unit *r; // the order of the group (next units)
	size_t chunkBegin(size_t c) const { return n * c / C; }
	static void task(size_t begin, size_t end, size_t, void *arg)
	{
		MsmSplitCtx& ctx = *(MsmSplitCtx*)arg;
		if (!msmChunkRangeOk(begin, end, ctx.C)) return;
		Unit y[F::maxSize];
		for (size_t c = begin; c < end; c++) {
			ctx.done[c]++;
			const size_t off = ctx.chunkBegin(c);
			const size_t nc = ctx.chunkBegin(c + 1) - off;
			size_t maxBitSize = 0;
			size_t nonZeroN = 0;
			for (size_t j = 0; j < nc; j++) {
				const size_t i = off + j;
				Unit *ya, *yb;
				if (ctx.neg) {
					ya = ctx.yp + (2 * off + j) * ctx.next;
					yb = ctx.yp + (2 * off + nc + j) * ctx.next;
				} else {
					ya = ctx.yp + i * ctx.next;
					yb = ctx.yp + (ctx.n + i) * ctx.next;
				}
				// a zero scalar (many in a witness of zkSNARK): no conversion and no split
				if (((const F*)ctx.yVec)[i].isZero()) {
					for (size_t k = 0; k < ctx.next; k++) {
						ya[k] = 0;
						yb[k] = 0;
					}
					if (ctx.neg) ctx.neg[i] = uint8_t(msmZeroA | msmZeroB);
					continue;
				}
				ctx.getUnitAt(y, ctx.yVec, i);
				const uint32_t r = msmSplitRaw(ya, yb, y, ctx.next, ctx.splitRaw, maxBitSize, ctx.r);
				nonZeroN += ((r & msmZeroA) == 0) + ((r & msmZeroB) == 0);
				if (ctx.neg) {
					ctx.neg[i] = uint8_t(r);
				} else {
					if (r & 1) G::neg(ctx.tbl[i], ctx.tbl[i]);
					if (r & 2) G::neg(ctx.tbl[ctx.n + i], ctx.tbl[ctx.n + i]);
				}
			}
			ctx.maxBit[c] = maxBitSize;
			if (ctx.nonZeroN) ctx.nonZeroN[c] = nonZeroN;
		}
	}
	// run the split (by par if C > 1) and set the max bit size (and the number of the non-zero split scalars if nonZeroN is set).
	// return false if the parallel-for violates the contract
	bool run(const ec::ParallelFor& par, size_t *pMaxBitSize, size_t *pNonZeroN = 0)
	{
		memset(done, 0, C);
		if (C > 1) {
			par.run(task, this, C);
		} else {
			task(0, 1, 0, this);
		}
		if (!msmChunksDoneOnce(done, C)) return false;
		size_t maxBitSize = 0;
		for (size_t c = 0; c < C; c++) {
			if (maxBit[c] > maxBitSize) maxBitSize = maxBit[c];
		}
		*pMaxBitSize = maxBitSize;
		if (pNonZeroN) {
			size_t sum = 0;
			for (size_t c = 0; nonZeroN && c < C; c++) sum += nonZeroN[c];
			*pNonZeroN = sum;
		}
		return true;
	}
};

// the max number of the chunks of the GLV split (the stack arrays of mulVecGLVlarge)
static const size_t MAX_PAR_CHUNKS = 1024;

// the number of the chunks of the GLV split: min(par.maxThreads, n / MCL_MSM_PAR_MIN_CHUNK, MAX_PAR_CHUNKS) if par is parallel
inline size_t msmSplitChunks(size_t n, const ec::ParallelFor& par)
{
	if (!par.isParallel()) return 1;
	size_t C = n / MCL_MSM_PAR_MIN_CHUNK;
	if (C > par.maxThreads) C = par.maxThreads;
	if (C > MAX_PAR_CHUNKS) C = MAX_PAR_CHUNKS;
	return C < 1 ? 1 : C;
}

// the chunked MsmBatch<G>::isNormalizedVec (the task of the parallel-for of the fused path of mulVecGLVlarge)
template<class G>
struct MsmNormalizedCtx {
	const G *xVec;
	size_t n;
	size_t C;
	uint8_t *flag; // [C] 1 if the chunk is normalized
	uint8_t *done; // [C]
	size_t chunkBegin(size_t c) const { return n * c / C; }
	static void task(size_t begin, size_t end, size_t, void *arg)
	{
		const MsmNormalizedCtx& ctx = *(const MsmNormalizedCtx*)arg;
		if (!msmChunkRangeOk(begin, end, ctx.C)) return;
		for (size_t c = begin; c < end; c++) {
			ctx.done[c]++;
			const size_t off = ctx.chunkBegin(c);
			ctx.flag[c] = MsmBatch<G>::isNormalizedVec(ctx.xVec + off, ctx.chunkBegin(c + 1) - off) ? 1 : 0;
		}
	}
	// set *pNormalized = true if all the points are normalized. return false if the parallel-for violates the contract
	bool run(const ec::ParallelFor& par, bool *pNormalized)
	{
		memset(done, 0, C);
		if (C > 1) {
			par.run(task, this, C);
		} else {
			task(0, 1, 0, this);
		}
		if (!msmChunksDoneOnce(done, C)) return false;
		*pNormalized = true;
		for (size_t c = 0; c < C; c++) {
			if (!flag[c]) {
				*pNormalized = false;
				break;
			}
		}
		return true;
	}
};

/*
	the min n not to split the scalars (0: always split): see MCL_MSM_NO_SPLIT_PAR_MIN_THREAD
	GLV::getNoSplitMinN() is required only if GLV::splitN > 2
*/
template<class GLV, bool = (GLV::splitN > 2)>
struct MsmNoSplit {
	static size_t getMinN(const ec::ParallelFor&) { return 0; }
};
template<class GLV>
struct MsmNoSplit<GLV, true> {
	static size_t getMinN(const ec::ParallelFor& par)
	{
		size_t minN = GLV::getNoSplitMinN();
		if (par.isParallel() && par.maxThreads >= MCL_MSM_NO_SPLIT_PAR_MIN_THREAD) {
			// mulVecCorePar requires n >= MCL_MSM_PAR_MIN_N
			size_t parMinN = (MCL_MSM_NO_SPLIT_PAR_WORK + par.maxThreads - 1) / par.maxThreads;
			if (parMinN < MCL_MSM_PAR_MIN_N) parMinN = MCL_MSM_PAR_MIN_N;
			if (minN == 0 || parMinN < minN) minN = parMinN;
		}
		return minN;
	}
};

/*
	the preprocess of mulVecGLVlarge without the split (the task of the parallel-for):
	tbl[i] = normalized xVec[i] and yp[i] = y for the scalar y of yVec[i], or tbl[i] = -xVec[i] and yp[i] = r - y if r - y < y
*/
template<class G>
struct MsmNoSplitCtx {
	typedef typename G::Fr F;
	fp::getUnitAtType getUnitAt;
	const G *xVec;
	const void *yVec;
	size_t n;
	size_t next;
	size_t C;
	Unit *yp;
	G *tbl;
	size_t *maxBit; // [C] the max bit size of the scalars of each chunk
	uint8_t *done; // [C]
	const Unit *r; // the order of the group (next units)
	size_t chunkBegin(size_t c) const { return n * c / C; }
	static void task(size_t begin, size_t end, size_t, void *arg)
	{
		MsmNoSplitCtx& ctx = *(MsmNoSplitCtx*)arg;
		if (!msmChunkRangeOk(begin, end, ctx.C)) return;
		for (size_t c = begin; c < end; c++) {
			ctx.done[c]++;
			const size_t off = ctx.chunkBegin(c);
			const size_t nc = ctx.chunkBegin(c + 1) - off;
			G::normalizeVec(ctx.tbl + off, ctx.xVec + off, nc);
			size_t maxBitSize = 0;
			for (size_t i = off; i < off + nc; i++) {
				Unit *y = ctx.yp + i * ctx.next;
				if (((const F*)ctx.yVec)[i].isZero()) {
					for (size_t k = 0; k < ctx.next; k++) y[k] = 0;
					continue;
				}
				ctx.getUnitAt(y, ctx.yVec, i);
				if (msmFoldSign(y, ctx.r, ctx.next)) G::neg(ctx.tbl[i], ctx.tbl[i]);
				const size_t bitSize = fp::getBitSize(y, ctx.next);
				if (bitSize > maxBitSize) maxBitSize = bitSize;
			}
			ctx.maxBit[c] = maxBitSize;
		}
	}
	// run the preprocess (by par if C > 1) and set the max bit size. return false if the parallel-for violates the contract
	bool run(const ec::ParallelFor& par, size_t *pMaxBitSize)
	{
		memset(done, 0, C);
		if (C > 1) {
			par.run(task, this, C);
		} else {
			task(0, 1, 0, this);
		}
		if (!msmChunksDoneOnce(done, C)) return false;
		size_t maxBitSize = 0;
		for (size_t c = 0; c < C; c++) {
			if (maxBit[c] > maxBitSize) maxBitSize = maxBit[c];
		}
		*pMaxBitSize = maxBitSize;
		return true;
	}
};

// the chunked cvtBaseGLV (the task of the parallel-for of the fused path of mulVecGLVlarge)
template<class G>
struct MsmCvtGLVCtx {
	const ec::MsmKernel *kernel;
	void *base;
	const G *xVec;
	const uint8_t *neg;
	size_t n;
	size_t C;
	uint8_t *done; // [C]
	size_t chunkBegin(size_t c) const { return n * c / C; }
	static void task(size_t begin, size_t end, size_t, void *arg)
	{
		const MsmCvtGLVCtx& ctx = *(const MsmCvtGLVCtx*)arg;
		if (!msmChunkRangeOk(begin, end, ctx.C)) return;
		for (size_t c = begin; c < end; c++) {
			ctx.done[c]++;
			const size_t off = ctx.chunkBegin(c);
			const size_t nc = ctx.chunkBegin(c + 1) - off;
			ctx.kernel->cvtBaseGLV((char*)ctx.base + 2 * off * ctx.kernel->pointSize, ctx.xVec + off, nc, ctx.neg + off);
		}
	}
	// return false if the parallel-for violates the contract
	bool run(const ec::ParallelFor& par)
	{
		memset(done, 0, C);
		if (C > 1) {
			par.run(task, this, C);
		} else {
			task(0, 1, 0, this);
		}
		return msmChunksDoneOnce(done, C);
	}
};

} // mcl::ec::local

/*
	the bucket method for n * splitN >= MCL_MSM_MIN_SPLIT_N (MCL_MSM_MIN_SPLIT_N_NO_BATCH for GT)
	return 1 if done, 0 if malloc fails, -1 if the tasks of par violate the contract (then retry sequentially)
*/
/*
	gather the points and the scalars of the non-zero split scalars of the fused path of mulVecGLVlarge (see MsmSplitCtx for the layout of yp and neg)
	apply = false: tbl[k] = xVec[i] and yOut[k] = a or b of the i-th scalar
	apply = true: tbl[k] is multiplied by lambda (for b) and negated by the sign (tbl is normalized between the two calls if necessary)
	return the number of the non-zero split scalars
*/
template<class GLV, class G>
size_t msmGatherNonZero(G *tbl, Unit *yOut, const G *xVec, const Unit *yp, const uint8_t *neg, size_t n, size_t C, size_t next, bool apply)
{
	size_t k = 0;
	for (size_t c = 0; c < C; c++) {
		const size_t off = n * c / C; // MsmSplitCtx::chunkBegin
		const size_t nc = n * (c + 1) / C - off;
		for (size_t j = 0; j < nc; j++) {
			const size_t i = off + j;
			const uint32_t f = neg[i];
			for (uint32_t ab = 0; ab < 2; ab++) {
				if (f & (ab == 0 ? local::msmZeroA : local::msmZeroB)) continue;
				if (apply) {
					if (ab) GLV::mulLambda(tbl[k], tbl[k]);
					if (f & (1u << ab)) G::neg(tbl[k], tbl[k]);
				} else {
					tbl[k] = xVec[i];
					bint::copyN(yOut + k * next, yp + (2 * off + ab * nc + j) * next, next);
				}
				k++;
			}
		}
	}
	return k;
}

template<class GLV, class G>
int mulVecGLVlargeCore(G& z, const G *xVec, const void *yVec, size_t n, size_t bucket, const ec::ParallelFor& par)
{
	const int splitN = GLV::splitN;
	assert(n > 0);
	uint8_t done[local::MAX_PAR_CHUNKS]; // the chunk counters of the tasks of par
	typedef typename G::Fr F;
	fp::getUnitAtType getUnitAt = fp::getUnitAtT<F>;
	typedef mcl::Unit Unit;
	const size_t next = F::getUnitSize();
	mpz_class u[splitN];
	Unit y[F::maxSize];

	const size_t ypByteSize = sizeof(Unit) * next * splitN * n;
	// the slot of the kept work buffers of this call (OUTER here, PAR and WORK in mulVecCore / mulVecCorePar): see msm_slot.hpp
	local::MsmSlotHolder slot(0);
	// the fixed-width split (no mpz) if available
	const local::SplitRawFunc splitRaw = (splitN == 2) ? local::getSplitRaw((const GLV*)0) : 0;
	size_t maxBitSize = 0; // of the split scalars (about MCL_GLV_RAW_BIT bits for G1 of BN / BLS12)
	/*
		the fused path: the SIMD kernel converts xVec and lambda(xVec) with the signs of the split scalars directly to its layout (cvtBaseGLV),
		so the copy of 2 n G (normalizeVec, mulLambda and neg) and its conversion (cvtBase in mulVecCore) are not needed
		(xVec is normalized to a copy of n G if it has a non-affine point)
	*/
	const ec::MsmKernel *kernel = local::MsmBatch<G>::getKernel(n * splitN);
	// the split (and cvtBaseGLV) are done in C chunks by the parallel-for par if parallel
	const size_t C = splitRaw ? local::msmSplitChunks(n, par) : 1;
	const size_t maxBitByteSize = sizeof(size_t) * C;
	const size_t kernelMinN = local::msmBatchMinN(kernel);
	if (splitRaw && kernel && kernel->cvtBaseGLV && n * splitN >= kernelMinN) {
		const size_t align = 64;
		const size_t baseByteSize = (kernel->pointSize * splitN * n + align - 1) / align * align;
		bool normalized;
		{
			uint8_t flag[local::MAX_PAR_CHUNKS];
			local::MsmNormalizedCtx<G> ctx = { xVec, n, C, flag, done };
			if (!ctx.run(par, &normalized)) return -1;
		}
		const size_t tmpByteSize = normalized ? 0 : (sizeof(G) * n + align - 1) / align * align;
		const size_t negByteSize = (n + align - 1) / align * align;
		// the points and the scalars of the non-zero split scalars if they are less than kernelMinN (see below)
		const size_t fewTblByteSize = (sizeof(G) * kernelMinN + align - 1) / align * align;
		const size_t fewYByteSize = sizeof(Unit) * next * kernelMinN;
		void *bp = slot.get(local::MsmSlot::OUTER, align + baseByteSize + tmpByteSize + negByteSize + fewTblByteSize + ypByteSize + maxBitByteSize * 2 + fewYByteSize);
		if (bp == 0) return 0;
		char *p = (char*)(((uintptr_t)bp + align - 1) & ~(uintptr_t)(align - 1));
		void *base = p; p += baseByteSize;
		G *tmp = local::alignedCast<G>(p); p += tmpByteSize;
		uint8_t *neg = (uint8_t*)p; p += negByteSize;
		G *fewTbl = local::alignedCast<G>(p); p += fewTblByteSize;
		Unit *yp = local::alignedCast<Unit>(p); p += ypByteSize;
		size_t *maxBit = local::alignedCast<size_t>(p); p += maxBitByteSize;
		size_t *nonZero = local::alignedCast<size_t>(p); p += maxBitByteSize;
		Unit *fewY = local::alignedCast<Unit>(p);
		size_t nonZeroN = 0;
		{
			local::MsmSplitCtx<G> ctx = { getUnitAt, yVec, n, next, C, splitRaw, yp, neg, 0, maxBit, nonZero, done, F::getOp().p };
			if (!ctx.run(par, &maxBitSize, &nonZeroN)) return -1;
		}
		if (maxBitSize == 0) {
			z.clear();
			return 1;
		}
		const size_t yUnitSize = (maxBitSize + UnitBitSize - 1) / UnitBitSize;
		/*
			if the non-zero split scalars are too few for the batch affine addition (e.g. small scalars, whose b are zero, or many zero scalars),
			then the kernel would convert the points to its layout and convert them back for each addition to a bucket.
			so only the points of the non-zero split scalars are gathered (with lambda and the signs) and added without the kernel
		*/
		const bool few = nonZeroN < kernelMinN;
		size_t fewN = 0;
		if (few) fewN = msmGatherNonZero<GLV, G>(fewTbl, fewY, xVec, yp, neg, n, C, next, false);
		if (!normalized) {
			G::normalizeVec(few ? fewTbl : tmp, few ? fewTbl : xVec, few ? fewN : n);
			if (!few) xVec = tmp;
		}
		if (few) {
			assert(fewN == nonZeroN);
			msmGatherNonZero<GLV, G>(fewTbl, fewY, xVec, yp, neg, n, C, next, true);
			mulVecLong(z, fewTbl, fewY, yUnitSize, next, fewN, bucket, false, par, maxBitSize, slot.s);
			return 1;
		}
		local::MsmCvtGLVCtx<G> ctx = { kernel, base, xVec, neg, n, C, done };
		if (!ctx.run(par)) return -1;
		return mulVecCore(z, (G*)0, yp, yUnitSize, next, n * splitN, bucket, false, par, maxBitSize, base, slot.s) == n * splitN ? 1 : 0;
	}

	// without the split for large n (G2): n points and the scalars of the full size
	const size_t noSplitMinN = local::MsmBatch<G>::enabled ? local::MsmNoSplit<GLV>::getMinN(par) : 0;
	if (noSplitMinN && n >= noSplitMinN) {
		const size_t C2 = local::msmSplitChunks(n, par);
		const size_t yByteSize = sizeof(Unit) * next * n;
		void *bp = slot.get(local::MsmSlot::OUTER, sizeof(G) * n + yByteSize + sizeof(size_t) * C2);
		if (bp == 0) return 0;
		G *tbl = (G*)bp;
		Unit *yp = (Unit*)(tbl + n);
		size_t *maxBit = local::alignedCast<size_t>((char*)yp + yByteSize);
		local::MsmNoSplitCtx<G> ctx = { getUnitAt, xVec, yVec, n, next, C2, yp, tbl, maxBit, done, F::getOp().p };
		if (!ctx.run(par, &maxBitSize)) return -1;
		if (maxBitSize == 0) {
			z.clear();
		} else {
			const size_t yUnitSize = (maxBitSize + UnitBitSize - 1) / UnitBitSize;
			mulVecLong(z, tbl, yp, yUnitSize, next, n, bucket, false, par, maxBitSize, slot.s);
		}
		return 1;
	}

	const size_t tblByteSize = sizeof(G) * splitN * n;
	void *bp = slot.get(local::MsmSlot::OUTER, tblByteSize + ypByteSize + maxBitByteSize);
	if (bp == 0) return 0;
	G *tbl = (G*)bp;

	Unit *yp = (Unit *)(tbl + splitN * n);
	size_t *maxBit = local::alignedCast<size_t>((char*)yp + ypByteSize);

	G::normalizeVec(tbl, xVec, n);
	for (int i = 1; i < splitN; i++) {
		for (size_t j = 0; j < n; j++) {
			GLV::mulLambda(tbl[i * n + j], tbl[(i - 1) * n + j]);
		}
	}
	if (splitRaw) {
		local::MsmSplitCtx<G> ctx = { getUnitAt, yVec, n, next, C, splitRaw, yp, 0, tbl, maxBit, 0, done, F::getOp().p };
		if (!ctx.run(par, &maxBitSize)) return -1;
	}
	for (size_t i = 0; splitRaw == 0 && i < n; i++) {
		getUnitAt(y, yVec, i);
		const bool folded = local::msmFoldSign(y, F::getOp().p, next);
		GLV::split(u, y);
		for (size_t j = 0; j < splitN; j++) {
			size_t idx = j * n + i;
			if (folded) u[j] = -u[j];
			if (u[j] < 0) {
				u[j] = -u[j];
				G::neg(tbl[idx], tbl[idx]);
			}
			bool b;
			mcl::gmp::getArray(&b, &yp[idx * next], next, u[j]);
			assert(b); (void)b;
			size_t bitSize = fp::getBitSize(&yp[idx * next], next);
			if (bitSize > maxBitSize) maxBitSize = bitSize;
		}
	}
	if (maxBitSize == 0) {
		z.clear();
	} else {
		const size_t yUnitSize = (maxBitSize + UnitBitSize - 1) / UnitBitSize;
		mulVecLong(z, tbl, yp, yUnitSize, next, n * splitN, bucket, false, par, maxBitSize, slot.s);
	}
	return 1;
}

template<class GLV, class G>
bool mulVecGLVlarge(G& z, const G *xVec, const void *yVec, size_t n, size_t bucket, const ec::ParallelFor& par)
{
	int r = mulVecGLVlargeCore<GLV, G>(z, xVec, yVec, n, bucket, par);
	// the slot of the parallel run is released (its buffers are kept) before the sequential retry
	if (r < 0) r = mulVecGLVlargeCore<GLV, G>(z, xVec, yVec, n, bucket, ec::ParallelFor::seq());
	return r > 0;
}

/*
	z += xVec[i] * yVec[i] for i = 0, ..., min(N, n)
	splitN = 2(G1) or 4(G2)
	w: window size
	for n <= 16
*/
template<class GLV, class G, int w>
static void mulVecGLVsmall(G& z, const G *xVec, const void* yVec, size_t n)
{
	assert(n <= mcl::fp::maxMulVecNGLV);
	const int splitN = GLV::splitN;
	const size_t tblSize = 1 << (w - 2);
	typedef typename G::Fr F;
	fp::getUnitAtType getUnitAt = fp::getUnitAtT<F>;
	typedef mcl::FixedArray<int8_t, sizeof(F) * 8 / splitN + splitN> NafArray;
	NafArray (*naf)[splitN] = (NafArray (*)[splitN])CYBOZU_ALLOCA(sizeof(NafArray) * n * splitN);
	// layout tbl[splitN][n][tblSize];
	G (*tbl)[tblSize] = (G (*)[tblSize])CYBOZU_ALLOCA(sizeof(G) * splitN * n * tblSize);
	mpz_class u[splitN];
	Unit y[F::maxSize];
	size_t maxBit = 0;

	for (size_t i = 0; i < n; i++) {
		getUnitAt(y, yVec, i);
		if (n == 1) {
			const size_t yn = bint::getRealSize(y, F::getUnitSize());
			if (yn <= 1 && mulSmallInt(z, xVec[0], y[0], false)) return;
		}
		GLV::split(u, y);

		for (int j = 0; j < splitN; j++) {
			bool b;
			gmp::getNAFwidth(&b, naf[i][j], u[j], w);
			assert(b); (void)b;
			if (naf[i][j].size() > maxBit) maxBit = naf[i][j].size();
		}

		G P2;
		G::dbl(P2, xVec[i]);
		tbl[0 * n + i][0] = xVec[i];
		for (size_t j = 1; j < tblSize; j++) {
			G::add(tbl[0 * n + i][j], tbl[0 * n + i][j - 1], P2);
		}
	}
	G::normalizeVec(&tbl[0][0], &tbl[0][0], n * tblSize);
	for (size_t i = 0; i < n; i++) {
		for (int k = 1; k < splitN; k++) {
			GLV::mulLambda(tbl[k * n + i][0], tbl[(k - 1) * n + i][0]);
		}
		for (size_t j = 1; j < tblSize; j++) {
			for (int k = 1; k < splitN; k++) {
				GLV::mulLambda(tbl[k * n + i][j], tbl[(k - 1) * n + i][j]);
			}
		}
	}
	z.clear();
	for (size_t i = 0; i < maxBit; i++) {
		const size_t bit = maxBit - 1 - i;
		G::dbl(z, z);
		for (size_t j = 0; j < n; j++) {
			for (int k = 0; k < splitN; k++) {
				local::addTbl(z, tbl[k * n + j], naf[j][k], bit);
			}
		}
	}
}

/*
	Q = x P
	splitN = 2(G1) or 4(G2)
	w: window size
*/
template<class GLV, class G>
void mulGLV_CT(G& Q, const G& P, const void *yVec)
{
	const size_t w = 4;
	typedef typename G::Fr F;
	fp::getUnitAtType getUnitAt = fp::getUnitAtT<F>;
	const int splitN = GLV::splitN;
	const size_t tblSize = 1 << w;
	G tbl[splitN][tblSize];
	bool negTbl[splitN];
	mpz_class u[splitN];
	Unit y[F::maxSize];
	getUnitAt(y, yVec, 0);
	GLV::split(u, y);
	for (int i = 0; i < splitN; i++) {
		if (u[i] < 0) {
			gmp::neg(u[i], u[i]);
			negTbl[i] = true;
		} else {
			negTbl[i] = false;
		}
		tbl[i][0].clear();
	}
	tbl[0][1] = P;
	for (size_t j = 2; j < tblSize; j++) {
		G::add(tbl[0][j], tbl[0][j - 1], P);
	}
	for (int i = 1; i < splitN; i++) {
		for (size_t j = 1; j < tblSize; j++) {
			GLV::mulLambda(tbl[i][j], tbl[i - 1][j]);
		}
	}
	for (int i = 0; i < splitN; i++) {
		if (negTbl[i]) {
			for (size_t j = 0; j < tblSize; j++) {
				G::neg(tbl[i][j], tbl[i][j]);
			}
		}
	}
	mcl::FixedArray<uint8_t, sizeof(F) * 8 / w + 1> vTbl[splitN];
	size_t loopN = 0;
	{
		size_t maxBitSize = 0;
		fp::BitIterator<Unit> itr[splitN];
		for (int i = 0; i < splitN; i++) {
			itr[i].init(gmp::getUnit(u[i]), gmp::getUnitSize(u[i]));
			size_t bitSize = itr[i].getBitSize();
			if (bitSize > maxBitSize) maxBitSize = bitSize;
		}
		loopN = (maxBitSize + w - 1) / w;
		for (int i = 0; i < splitN; i++) {
			bool b = vTbl[i].resize(loopN);
			assert(b);
			(void)b;
			for (size_t j = 0; j < loopN; j++) {
				vTbl[i][loopN - 1 - j] = (uint8_t)itr[i].getNext(w);
			}
		}
	}
	Q.clear();
	for (size_t k = 0; k < loopN; k++) {
		for (size_t i = 0; i < w; i++) {
			G::dbl(Q, Q);
		}
		for (size_t i = 0; i < splitN; i++) {
			uint8_t v = vTbl[i][k];
			G::add(Q, Q, tbl[i][v]);
		}
	}
}

// return false if malloc fails or n is not in a target range
template<class GLV, class G>
bool mulVecGLVT(G& z, const G *xVec, const void *yVec, size_t n, bool constTime, size_t b, const ec::ParallelFor& par)
{
	if (n == 1 && constTime) {
		mulGLV_CT<GLV, G>(z, xVec[0], yVec);
		return true;
	}
	if (n <= mcl::fp::maxMulVecNGLV) {
		mulVecGLVsmall<GLV, G, 5>(z, xVec, yVec, n);
		return true;
	}
	const size_t minSplitN = local::MsmBatch<G>::enabled ? MCL_MSM_MIN_SPLIT_N : MCL_MSM_MIN_SPLIT_N_NO_BATCH;
	if (n * GLV::splitN >= minSplitN) {
		return mulVecGLVlarge<GLV, G>(z, xVec, yVec, n, b, par);
	}
	return false;
}

#ifndef MCL_MSM_FOLD_W
	// the window size of the NAF of foldVecGLV1T (2^(w-2) points of the table per split scalar and per output)
	#define MCL_MSM_FOLD_W 5
#endif
#ifndef MCL_MSM_FOLD_CHUNK
	// the number of the outputs of a chunk of foldVecGLV1T (one inversion per chunk and per addition,
	// the work area is (1 + yn (2^(w-1) + 1)) * MCL_MSM_FOLD_CHUNK points of (x, y): 2.2 MiB for yn = 8 and a 256-bit Fp)
	// Xeon w9-3495X (BN254, yn = 8, w = 5, us per output): 64: 53.8, 128: 50.1, 256: 47.3, 512: 47.4 (w = 4: 53.6, w = 6: 51.5 for 128)
	#define MCL_MSM_FOLD_CHUNK 256
#endif
#ifndef MCL_MSM_FOLD_MIN_M
	// foldVecGLV1T is used if the number of the outputs >= MCL_MSM_FOLD_MIN_M (the inversion is shared by the outputs of a chunk)
	#define MCL_MSM_FOLD_MIN_M 32
#endif

/*
	z[i] = sum_{t<yn} yVec[t] xVec[t * stride + i] for i in [0, zn) (EcT::foldVec)
	return false if not supported (then the caller uses the generic one):
	yn = 0 or yn > maxMulVecNGLV, zn < MCL_MSM_FOLD_MIN_M, a point of xVec is not affine, the curve has the point (0, 0) or the allocation fails
	G: EcT with the GLV of GLV1T<G> (yVec[t] = a + b lambda)

	The scalars are common to all the outputs, so the NAF digits and the sequence of the doublings and the additions
	of the NAF method (mulVecGLVsmall) are the same for all i. The outputs of a chunk (L <= MCL_MSM_FOLD_CHUNK) are
	computed together in the affine coordinates by addAffineBatch (5M + 1S + inv/L per addition instead of 7M + 4S of J+A).
	pts[] in the layout (x, y) (the zero point is (0, 0)):
	  [0, L): the accumulators
	  L (1 + j 2 yn + s) + i: (2j + 1) Q(s, i) (j < 2^(w-2)) where Q(t, i) = xVec[t stride + i], Q(yn + t, i) = lambda Q(t, i) (t < yn)
	  L (1 + 2 yn 2^(w-2) + t) + i: 2 Q(t, i)
	the zero point, the doubling and A = -B are handled by addAffineBatch.
*/
template<class G>
bool foldVecGLV1T(G *z, const G *xVec, const void *yVec, size_t yn, size_t zn, size_t stride)
{
#ifdef MCL_DONT_USE_MALLOC
	(void)z; (void)xVec; (void)yVec; (void)yn; (void)zn; (void)stride;
	return false;
#else
	typedef GLV1T<G> GLV;
	typedef typename G::Fr F;
	typedef typename G::Fp BaseF;
	typedef local::MsmPtXY<G> T;
	typedef typename T::Pt Pt;
	const int w = MCL_MSM_FOLD_W;
	const size_t tblSize = size_t(1) << (w - 2);
	const size_t maxN = mcl::fp::maxMulVecNGLV;
	if (yn == 0 || yn > maxN || zn < MCL_MSM_FOLD_MIN_M) return false;
	if (G::b_.isZero()) return false;
	typedef mcl::FixedArray<int8_t, sizeof(F) * 8 / 2 + 2> NafArray;
	NafArray *naf = (NafArray*)CYBOZU_ALLOCA(sizeof(NafArray) * yn * 2);
	size_t maxBit = 0;
	{
		fp::getUnitAtType getUnitAt = fp::getUnitAtT<F>;
		mpz_class u[2];
		Unit y[F::maxSize];
		for (size_t t = 0; t < yn; t++) {
			getUnitAt(y, yVec, t);
			GLV::split(u, y);
			for (int k = 0; k < 2; k++) {
				NafArray& v = naf[k * yn + t];
				bool b;
				gmp::getNAFwidth(&b, v, u[k], w);
				assert(b); (void)b;
				if (v.size() > maxBit) maxBit = v.size();
			}
		}
	}
	const size_t B = (zn < size_t(MCL_MSM_FOLD_CHUNK)) ? zn : size_t(MCL_MSM_FOLD_CHUNK);
	const size_t ptN = (1 + 2 * yn * tblSize + yn) * B;
	const size_t idxN = yn * B;
	const size_t workN = 3 * MCL_MSM_BATCH_SUB;
	mcl::Array<Pt> ptsArr;
	mcl::Array<BaseF> workArr;
	mcl::Array<uint32_t> idxArr;
	if (!ptsArr.resize(ptN) || !workArr.resize(workN) || !idxArr.resize(idxN * 2)) return false;
	Pt *pts = ptsArr.data();
	BaseF *work = workArr.data();
	uint32_t *ia = idxArr.data();
	uint32_t *ib = ia + idxN;
	const BaseF& rw = GLV::rw;
	bool ok = true;
	for (size_t begin = 0; begin < zn && ok; begin += B) {
		const size_t L = (zn - begin < B) ? zn - begin : B;
		const size_t dblOff = L * (1 + 2 * yn * tblSize);
		// Q(t, i)
		for (size_t t = 0; t < yn && ok; t++) {
			const G *src = xVec + t * stride + begin;
			Pt *dst = pts + L * (1 + t);
			for (size_t i = 0; i < L; i++) {
				const G& P = src[i];
				if (P.z.isZero()) {
					T::clear(dst[i]);
				} else if (P.z.isOne()) {
					dst[i].x = P.x;
					dst[i].y = P.y;
				} else {
					ok = false;
					break;
				}
			}
		}
		if (!ok) break;
		// 2 Q(t, i)
		for (size_t k = 0; k < yn * L; k++) ia[k] = uint32_t(L + k);
		local::addAffineBatch<false, T, G>(pts + dblOff, pts, ia, ia, yn * L, work);
		// (2j + 1) Q(t, i) = (2j - 1) Q(t, i) + 2 Q(t, i)
		for (size_t k = 0; k < yn * L; k++) ib[k] = uint32_t(dblOff + k);
		for (size_t j = 1; j < tblSize; j++) {
			for (size_t k = 0; k < yn * L; k++) ia[k] = uint32_t(L * (1 + (j - 1) * 2 * yn) + k);
			local::addAffineBatch<false, T, G>(pts + L * (1 + j * 2 * yn), pts, ia, ib, yn * L, work);
		}
		// lambda (x, y) = (rw x, y)
		for (size_t j = 0; j < tblSize; j++) {
			const Pt *src = pts + L * (1 + j * 2 * yn);
			Pt *dst = pts + L * (1 + j * 2 * yn + yn);
			for (size_t k = 0; k < yn * L; k++) {
				BaseF::mul(dst[k].x, src[k].x, rw);
				dst[k].y = src[k].y;
			}
		}
		memset((void*)pts, 0, sizeof(Pt) * L);
		for (size_t i = 0; i < L; i++) ia[i] = uint32_t(i);
		bool started = false;
		for (size_t bit = maxBit; bit-- > 0;) {
			if (started) local::addAffineBatch<false, T, G>(pts, pts, ia, ia, L, work);
			for (size_t s = 0; s < 2 * yn; s++) {
				const NafArray& v = naf[s];
				if (bit >= v.size()) continue;
				const int d = v[bit];
				if (d == 0) continue;
				const size_t j = size_t(((d < 0) ? -d : d) - 1) >> 1;
				const uint32_t off = uint32_t(L * (1 + j * 2 * yn + s)) | ((d < 0) ? local::msmSign : 0);
				for (size_t i = 0; i < L; i++) ib[i] = off + uint32_t(i);
				local::addAffineBatch<false, T, G>(pts, pts, ia, ib, L, work);
				started = true;
			}
		}
		for (size_t i = 0; i < L; i++) {
			G& o = z[begin + i];
			if (T::isZero(pts[i])) {
				o.clear();
			} else {
				o.x = pts[i].x;
				o.y = pts[i].y;
				o.z = 1;
			}
		}
	}
	return ok;
#endif
}

#endif

} // mcl::ec

#ifndef MCL_GLV_ONLY_FUNC

/*
	x = sqrt(-3) in F (the value which F::squareRoot returns)
	take it from the table of the primes (src/prime_tbl.hpp) if the modulus is in it
	return false if -3 is not a square
*/
template<class F>
bool getSqrtMinus3(F& x)
{
	const fp::Op& op = F::getOp();
	const fp::PrimeInfo& info = fp::primeInfoTbl[op.pId];
	if (op.pId != fp::PRIME_UNKNOWN && info.sqrtM3) {
		bool b;
		mpz_class t;
		gmp::setArray(&b, t, info.sqrtM3, (info.bitSize + 63) / 64);
		if (!b) return false;
		x.setMpz(&b, t);
		return b;
	}
	return F::squareRoot(x, -3);
}

#include "glv_param.hpp"

// r = the order of Ec
template<class Ec>
struct GLV1T {
	typedef GLV1T<Ec> GLV1;
	typedef typename Ec::Fp Fp;
	typedef typename Ec::Fr Fr; // the scalar field (mcl::Fr for G1, mcl::Fp for GG)
	static const int splitN = 2;
	static Fp rw; // rw = 1 / w = (-1 - sqrt(-3)) / 2
	static size_t rBitSize;
	static mpz_class v0, v1;
	static mpz_class B[2][2];
	static bool isBLS12;
	/*
		the fixed-width split without mpz (0 if not available, then split() uses mpz)
		x = a + b lambda mod r, |a|, |b| < 2^H (a, b: rawN Unit), return the sign bits (bit0: a < 0, bit1: b < 0)
		x: the lower 2H bits of the scalar (x < r < 2^(2H))
		H = MCL_GLV_RAW_BIT = 128 (192 if MCL_USE_GRUMPKIN=2: the 382-bit r)
	*/
	typedef uint32_t (*SplitRawFunc)(Unit *a, Unit *b, const Unit *x);
	static SplitRawFunc splitRaw;
	static const size_t rawN = MCL_GLV_RAW_BIT / UnitBitSize;
	// the parameters of splitRawTbl (see src/glv_param.hpp)
	static const size_t xn = rawN * 2; // the size of x of splitRaw
	static const size_t bn = (MCL_GLV_RAW_BIT + 64) / UnitBitSize; // the size of BU
	static Unit v0U[xn];
	static Unit v1U[xn];
	static Unit BU[2][2][bn]; // |B[i][j]| < 2^(H + UnitBitSize): BU[i][j][rawN] is the top Unit, BU[i][j][k] = 0 for k > rawN
	static uint32_t Bneg; // the bit (i * 2 + j) is set if B[i][j] < 0
	static Unit LU[rawN]; // L = z^2 - 1 for BLS12
	static Unit qU[rawN]; // floor(2^rBitSize / L) for BLS12
public:
#ifndef CYBOZU_DONT_USE_STRING
	static void dump(const mpz_class& x)
	{
		printf("\"%s\",\n", mcl::gmp::getStr(x, 16).c_str());
	}
	static void dump()
	{
		printf("\"%s\",\n", rw.getStr(16).c_str());
		printf("%d,\n", (int)rBitSize);
		dump(v0);
		dump(v1);
		dump(B[0][0]); dump(B[0][1]); dump(B[1][0]); dump(B[1][1]);
	}
#endif
	/*
		L (x, y) = (rw x, y)
	*/
	static void mulLambda(Ec& Q, const Ec& P)
	{
		Fp::mul(Q.x, P.x, rw);
		Q.y = P.y;
		Q.z = P.z;
	}
	/*
		x = u[0] + u[1] * lambda mod r
		x[Fr::getUnitSize()] < r
	*/
	static void split(mpz_class u[2], const Unit *_x)
	{
		const fp::Op& op = Fr::getOp();
		assert(bint::cmpLtN(_x, op.p, op.N)); // _x < r
		bool ok;
		if (splitRaw) {
			Unit a[rawN], b[rawN];
			const uint32_t neg = splitRaw(a, b, _x);
			gmp::setArray(&ok, u[0], a, rawN);
			assert(ok);
			gmp::setArray(&ok, u[1], b, rawN);
			assert(ok);
			(void)ok;
			if (neg & 1) u[0] = -u[0];
			if (neg & 2) u[1] = -u[1];
			return;
		}
		mpz_class x;
		gmp::setArray(&ok, x, _x, op.N);
		assert(ok);
		(void)ok;
		mpz_class& a = u[0];
		mpz_class& b = u[1];
		if (isBLS12) {
			// x = (a + b L) mod r
			b = (x * v0) >> rBitSize;
			a = x - b * B[0][0];
			return;
		}
		mpz_class t;
		t = (x * v0) >> rBitSize;
		b = (x * v1) >> rBitSize;
		a = x - (t * B[0][0] + b * B[1][0]);
		b = - (t * B[0][1] + b * B[1][1]);
	}
	/*
		the fixed-width version of split for BLS12 in glv1ParamBLS12Tbl
		x = a + b L, 0 <= a < L, 0 <= b <= L+1 (L = z^2-1, r = L^2 + L + 1)
		b = ((x >> (rBitSize - 128)) q) >> 128 with q = floor(2^rBitSize / L), a = x - bL
		b <= x/L so a >= 0, and a < 2L is verified in src/gen_glv.py, so a -= L, b += 1 once if a >= L
	*/
	static uint32_t splitRawBLS12(Unit *a, Unit *b, const Unit *x)
	{
		const Unit *L = LU;
		Unit xH[rawN]; // x >> (rBitSize - 128) < 2^128 because x < r < 2^rBitSize
		shrRaw(xH, x, rBitSize - 128);
		Unit t[rawN * 2];
		bint::mulT<rawN>(t, xH, qU);
		bint::copyT<rawN>(b, t + rawN); // (xH q) >> 128
		bint::mulT<rawN>(t, b, L); // bL
		bint::subT<rawN * 2>(t, x, t); // x - bL < 2L (may be 129 bits)
		Unit d = bint::subT<rawN>(a, t, L);
		if (t[rawN] - d == 0) { // x - bL >= L
			Unit one[rawN];
			bint::clearT<rawN>(one);
			one[0] = 1;
			bint::addT<rawN>(b, b, one);
		} else {
			bint::copyT<rawN>(a, t);
		}
		return 0;
	}
	// y[rawN] = (x >> s) mod 2^H; x must have (s / UnitBitSize) + rawN + 1 Unit (+ rawN if s is a multiple of UnitBitSize)
	static void shrRaw(Unit *y, const Unit *x, size_t s)
	{
		const size_t q = s / UnitBitSize;
		const size_t rem = s % UnitBitSize;
		if (rem == 0) {
			bint::copyT<rawN>(y, x + q);
		} else {
			Unit t[rawN + 1];
			bint::shrN(t, x + q, rem, rawN + 1);
			bint::copyT<rawN>(y, t);
		}
	}
	// y[rawN] = |x[xn]| (x is two's complement and |x| < 2^H), return 1 if x < 0
	static uint32_t absRaw(Unit *y, Unit *x)
	{
		const uint32_t neg = uint32_t(x[xn - 1] >> (UnitBitSize - 1));
		if (neg) {
			Unit zero[xn];
			bint::clearT<xn>(zero);
			bint::subT<xn>(x, zero, x);
		}
		bint::copyT<rawN>(y, x);
		for (size_t i = rawN; i < xn; i++) {
			assert(x[i] == 0);
			(void)x;
		}
		return neg;
	}
	/*
		the fixed-width version of split for BN and secp256k1 in glv1ParamBNTbl (H = 128) and for glv1ParamWideTbl (H = 192)
		t = (x v0 + 2^(rBitSize-1)) >> rBitSize, b0 = (x v1 + 2^(rBitSize-1)) >> rBitSize (rounding, rBitSize = 2H + 64)
		a = x - (t B00 + b0 B10), b = -(t B01 + b0 B11) (mod 2^(2H))
		|a|, |b| < 2^H is verified in src/gen_glv.py (the intermediate values may wrap mod 2^(2H))
	*/
	static uint32_t splitRawTbl(Unit *a, Unit *b, const Unit *x)
	{
		Unit t[rawN], b0[rawN];
		{
			Unit z[xn * 2];
			bint::mulT<xn>(z, x, v0U);
			roundShrRaw(t, z, rBitSize);
			bint::mulT<xn>(z, x, v1U);
			roundShrRaw(b0, z, rBitSize);
		}
		Unit p0[xn], p1[xn], acc[xn];
		// a = x - (B00 t + B10 b0)
		mulB(p0, t, BU[0][0]);
		mulB(p1, b0, BU[1][0]);
		bint::copyT<xn>(acc, x);
		if (Bneg & 1) bint::addT<xn>(acc, acc, p0); else bint::subT<xn>(acc, acc, p0);
		if (Bneg & 4) bint::addT<xn>(acc, acc, p1); else bint::subT<xn>(acc, acc, p1);
		uint32_t neg = absRaw(a, acc);
		// b = -(B01 t + B11 b0)
		mulB(p0, t, BU[0][1]);
		mulB(p1, b0, BU[1][1]);
		bint::clearT<xn>(acc);
		if (Bneg & 2) bint::addT<xn>(acc, acc, p0); else bint::subT<xn>(acc, acc, p0);
		if (Bneg & 8) bint::addT<xn>(acc, acc, p1); else bint::subT<xn>(acc, acc, p1);
		neg |= absRaw(b, acc) << 1;
		return neg;
	}
	// y[xn] = (t[rawN] * B) mod 2^(2H) where B = B[rawN] 2^H + B[0..rawN)
	static void mulB(Unit *y, const Unit *t, const Unit *B)
	{
		bint::mulT<rawN>(y, t, B);
		const Unit top = B[rawN];
		if (top) {
			Unit q[rawN + 1];
			bint::mulUnitT<rawN>(q, t, top);
			bint::addT<rawN>(y + rawN, y + rawN, q);
		}
	}
	// y[rawN] = ((x[xn * 2] + 2^(s-1)) >> s) mod 2^H; x is broken
	static void roundShrRaw(Unit *y, Unit *x, size_t s)
	{
		const size_t q = (s - 1) / UnitBitSize;
		const Unit half = Unit(1) << ((s - 1) % UnitBitSize);
		assert(q < xn * 2);
		bint::addUnit(x + q, xn * 2 - q, half);
		shrRaw(y, x, s);
	}
	// Unit y[yn] = uint64_t x[xn]
	static void cvtU64ToUnit(Unit *y, size_t yn, const uint64_t *x, size_t xn)
	{
		const size_t m = 64 / UnitBitSize;
		assert(yn == xn * m);
		(void)yn;
		for (size_t i = 0; i < xn; i++) {
			for (size_t j = 0; j < m; j++) {
				y[i * m + j] = Unit(x[i] >> (j * UnitBitSize));
			}
		}
	}
	static void setMpz(mpz_class& z, const uint64_t *x, size_t xn, bool neg)
	{
		const size_t m = 64 / UnitBitSize;
		Unit u[6 * m];
		assert(xn <= 6);
		cvtU64ToUnit(u, xn * m, x, xn);
		bool b;
		gmp::setArray(&b, z, u, xn * m);
		assert(b);
		(void)b;
		if (neg) z = -z;
	}
	/*
		set the parameters from glv1ParamBNTbl / glv1ParamBLS12Tbl / glv1ParamWideTbl (generated by src/gen_glv.py)
		return false if not found
		The key is the pair of the id of p and r (src/prime_tbl.hpp): the curves y^2 = x^3 + b over Fp
		of the same order r are isomorphic by (x, y) -> (u^2 x, u^3 y), which commutes with (x, y) -> (rw x, y),
		so the parameters do not depend on b.
	*/
	static bool useParamTbl()
	{
		const int pId = Fp::getOp().pId;
		const int rId = Fr::getOp().pId;
		if (pId == fp::PRIME_UNKNOWN || rId == fp::PRIME_UNKNOWN) return false;
		if (!Ec::a_.isZero()) return false;
		bool b;
		if (Fr::getOp().bitSize > 256) {
			// MCL_GLV_RAW_BIT = 192 (MCL_USE_GRUMPKIN=2): splitRawTbl, otherwise split() by mpz (no splitRaw)
			for (size_t i = 0; i < CYBOZU_NUM_OF_ARRAY(glv1ParamWideTbl); i++) {
				const GLV1ParamWide& prm = glv1ParamWideTbl[i];
				if (prm.pId != pId || prm.rId != rId) continue;
				rw.setStr(&b, prm.rw, 16);
				if (!b) return false;
				isBLS12 = false;
				rBitSize = prm.shift;
				setMpz(v0, prm.v0, 6, false);
				setMpz(v1, prm.v1, 6, false);
				for (int j = 0; j < 2; j++) {
					for (int k = 0; k < 2; k++) {
						setMpz(B[j][k], prm.B[j][k], 4, (prm.Bneg & (1 << (j * 2 + k))) != 0);
					}
				}
				splitRaw = 0;
#if MCL_GLV_RAW_BIT == 192
				for (int j = 0; j < 2; j++) {
					for (int k = 0; k < 2; k++) {
						cvtU64ToUnit(BU[j][k], bn, prm.B[j][k], 4);
					}
				}
				cvtU64ToUnit(v0U, xn, prm.v0, 6);
				cvtU64ToUnit(v1U, xn, prm.v1, 6);
				Bneg = prm.Bneg;
				splitRaw = splitRawTbl;
#endif
				return true;
			}
			return false;
		}
#if MCL_GLV_RAW_BIT != 128
		// the tables of r <= 256 bits are for the split of 128 bits
		return false;
#else
		for (size_t i = 0; i < CYBOZU_NUM_OF_ARRAY(glv1ParamBNTbl); i++) {
			const GLV1ParamBN& prm = glv1ParamBNTbl[i];
			if (prm.pId != pId || prm.rId != rId) continue;
			rw.setStr(&b, prm.rw, 16);
			if (!b) return false;
			isBLS12 = false;
			rBitSize = prm.shift;
			setMpz(v0, prm.v0, 4, false);
			setMpz(v1, prm.v1, 4, false);
			for (int j = 0; j < 2; j++) {
				for (int k = 0; k < 2; k++) {
					setMpz(B[j][k], prm.B[j][k], 3, (prm.Bneg & (1 << (j * 2 + k))) != 0);
					cvtU64ToUnit(BU[j][k], bn, prm.B[j][k], 3);
					for (size_t m = rawN + 1; m < bn; m++) {
						assert(BU[j][k][m] == 0);
						(void)m;
					}
				}
			}
			cvtU64ToUnit(v0U, xn, prm.v0, 4);
			cvtU64ToUnit(v1U, xn, prm.v1, 4);
			Bneg = prm.Bneg;
			splitRaw = splitRawTbl;
			return true;
		}
		for (size_t i = 0; i < CYBOZU_NUM_OF_ARRAY(glv1ParamBLS12Tbl); i++) {
			const GLV1ParamBLS12& prm = glv1ParamBLS12Tbl[i];
			if (prm.pId != pId || prm.rId != rId) continue;
			rw.setStr(&b, prm.rw, 16);
			if (!b) return false;
			isBLS12 = true;
			rBitSize = prm.rBitSize;
			setMpz(B[0][0], prm.L, 2, false); // for dump
			cvtU64ToUnit(LU, rawN, prm.L, 2);
			cvtU64ToUnit(qU, rawN, prm.q, 2);
			splitRaw = splitRawBLS12;
			return true;
		}
		return false;
#endif
	}
};

// rw = 1 / w = (-1 - sqrt(-3)) / 2
template<class Ec> typename Ec::Fp GLV1T<Ec>::rw;
template<class Ec> size_t GLV1T<Ec>::rBitSize;
template<class Ec> mpz_class GLV1T<Ec>::v0;
template<class Ec> mpz_class GLV1T<Ec>::v1;
template<class Ec> mpz_class GLV1T<Ec>::B[2][2];
template<class Ec> bool GLV1T<Ec>::isBLS12;
template<class Ec> typename GLV1T<Ec>::SplitRawFunc GLV1T<Ec>::splitRaw;
template<class Ec> Unit GLV1T<Ec>::v0U[GLV1T<Ec>::xn];
template<class Ec> Unit GLV1T<Ec>::v1U[GLV1T<Ec>::xn];
template<class Ec> Unit GLV1T<Ec>::BU[2][2][GLV1T<Ec>::bn];
template<class Ec> uint32_t GLV1T<Ec>::Bneg;
template<class Ec> Unit GLV1T<Ec>::LU[GLV1T<Ec>::rawN];
template<class Ec> Unit GLV1T<Ec>::qU[GLV1T<Ec>::rawN];

/*
	Software implementation of Attribute-Based Encryption: Appendixes
	GLV for G1 on BN/BLS12
*/
struct GLV1 : GLV1T<G1> {
	static void init(const mpz_class& z, bool isBLS12)
	{
		GLV1::isBLS12 = isBLS12;
		splitRaw = 0;
		if (useParamTbl()) return;
		bool b = getSqrtMinus3(rw);
		assert(b);
		(void)b;
		rw = -(rw + 1) / 2;
		rBitSize = Fr::getOp().bitSize;
		if (isBLS12) {
			/*
				BLS12
				L = z^4
				(-z^2+1) + L = 0
				1 + z^2 L = 0
			*/
			// only B[0][0] and v0 are used
			const mpz_class& r = Fr::getOp().mp;
			B[0][0] = z * z - 1; // L
			v0 = (B[0][0] << rBitSize) / r;
		} else {
			/*
				BN
				L = 36z^4 - 1
				(6z^2+2z) - (2z+1)   L = 0
				(-2z-1) - (6z^2+4z+1)L = 0
			*/
			B[0][0] = 6 * z * z + 2 * z;
			B[0][1] = -2 * z - 1;
			B[1][0] = -2 * z - 1;
			B[1][1] = -6 * z * z - 4 * z - 1;
			// [v0 v1] = [r 0] * B^(-1)
			const mpz_class& r = Fr::getOp().mp;
			v0 = ((-B[1][1]) << rBitSize) / r;
			v1 = ((B[1][0]) << rBitSize) / r;
		}
	}
};

/*
	GLV method for G2 and GT on BN/BLS12
*/
struct GLV2 {
	static const int splitN = 4;
	static size_t rBitSize;
	static mpz_class B[4][4];
	static mpz_class v[4];
	static mpz_class z;
	static mpz_class abs_z;
	static bool isBLS12;
	/*
		the min n of G2::mulVec without the split (sequential): see MCL_MSM_NO_SPLIT_PAR_MIN_THREAD
		the split is slower from n = 2^16 (BN_SNARK1) and 2^18 (BLS12-381) on x64
		(the split scalars of BN are 65 bits, which requires one more window)
	*/
	static size_t getNoSplitMinN()
	{
		return size_t(1) << (isBLS12 ? 18 : 16);
	}
	static void init(const mpz_class& z, bool isBLS12 = false)
	{
		const mpz_class& r = Fr::getOp().mp;
		GLV2::z = z;
		GLV2::abs_z = z < 0 ? -z : z;
		GLV2::isBLS12 = isBLS12;
		rBitSize = Fr::getOp().bitSize;
		rBitSize = (rBitSize + mcl::UnitBitSize - 1) & ~(mcl::UnitBitSize - 1);// a little better size
		mpz_class z2p1 = z * 2 + 1;
		B[0][0] = z + 1;
		B[0][1] = z;
		B[0][2] = z;
		B[0][3] = -2 * z;
		B[1][0] = z2p1;
		B[1][1] = -z;
		B[1][2] = -(z + 1);
		B[1][3] = -z;
		B[2][0] = 2 * z;
		B[2][1] = z2p1;
		B[2][2] = z2p1;
		B[2][3] = z2p1;
		B[3][0] = z - 1;
		B[3][1] = 2 * z2p1;
		B[3][2] =  -2 * z + 1;
		B[3][3] = z - 1;
		/*
			v[] = [r 0 0 0] * B^(-1) = [2z^2+3z+1, 12z^3+8z^2+z, 6z^3+4z^2+z, -(2z+1)]
		*/
		const char *zBN254 = "-4080000000000001";
		mpz_class t;
		bool b;
		mcl::gmp::setStr(&b, t, zBN254, 16);
		assert(b);
		(void)b;
		if (z == t) {
			static const char *vTblBN254[] = {
				"e00a8e7f56e007e5b09fe7fdf43ba998",
				"-152aff56a8054abf9da75db2da3d6885101e5fd3997d41cb1",
				"-a957fab5402a55fced3aed96d1eb44295f40f136ee84e09b",
				"-e00a8e7f56e007e929d7b2667ea6f29c",
			};
			for (int i = 0; i < 4; i++) {
				mcl::gmp::setStr(&b, v[i], vTblBN254[i], 16);
				assert(b);
				(void)b;
			}
		} else {
			v[0] = ((1 + z * (3 + z * 2)) << rBitSize) / r;
			v[1] = ((z * (1 + z * (8 + z * 12))) << rBitSize) / r;
			v[2] = ((z * (1 + z * (4 + z * 6))) << rBitSize) / r;
			v[3] = -((z * (1 + z * 2)) << rBitSize) / r;
		}
	}
	/*
		u[] = [x, 0, 0, 0] - v[] * x * B
	*/
	// x[Fr::getUnitSize()] < r
	static void split(mpz_class u[4], const Unit *_x)
	{
		const fp::Op& op = Fr::getOp();
		assert(bint::cmpLtN(_x, op.p, op.N)); // _x < r
		mpz_class x;
		bool ok;
		gmp::setArray(&ok, x, _x, op.N);
		assert(ok);
		(void)ok;
		if (isBLS12) {
			/*
				Frob(P) = zP
				x = u[0] + u[1] z + u[2] z^2 + u[3] z^3
			*/
			bool isNeg = false;
			mpz_class t = x;
			if (t < 0) {
				t = -t;
				isNeg = true;
			}
			for (int i = 0; i < 4; i++) {
				// t = t / abs_z, u[i] = t % abs_z
				mcl::gmp::divmod(t, u[i], t, abs_z);
				if (((z < 0) && (i & 1)) ^ isNeg) {
					u[i] = -u[i];
				}
			}
			return;
		}
		// BN
		mpz_class t[4];
		for (int i = 0; i < 4; i++) {
			t[i] = (x * v[i]) >> rBitSize;
		}
		for (int i = 0; i < 4; i++) {
			u[i] = (i == 0) ? x : 0;
			for (int j = 0; j < 4; j++) {
				u[i] -= t[j] * B[j][i];
			}
		}
	}
	template<class T>
	static void mulLambda(T& Q, const T& P)
	{
		Frobenius(Q, P);
	}
};

size_t GLV2::rBitSize = 0;
mpz_class GLV2::B[4][4];
mpz_class GLV2::v[4];
mpz_class GLV2::z;
mpz_class GLV2::abs_z;
bool GLV2::isBLS12 = false;

#endif

} // mcl
