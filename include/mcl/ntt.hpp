#pragma once
/**
	@file
	@brief NTT (number theoretic transform) on Fr
	@author MITSUNARI Shigeo(@herumi)
	@license modified new BSD license
	http://opensource.org/licenses/BSD-3-Clause

	Ntt<Fr> ntt;
	ntt.init(N); // N = 2^bitN <= 2^getMaxBitN()
	ntt.ntt(x); // x[i] = sum_{j<N} x[j] w^(i j)
	ntt.intt(x); // the inverse

	w = getW() is a primitive N-th root of unity: w = root^(2^(s - bitN)) where r - 1 = 2^s t (t: odd), root = q^t and
	q is the smallest quadratic non-residue of Fr (q = 5 for BN_SNARK1 and BLS12-381).
	getMaxBitN() = s is 28 for BN_SNARK1 and 32 for BLS12-381 (2 for mcl::BN254, which is another curve).

	the order of the elements:
	N (natural): x[i] is the i-th element.
	R (bit-reversed): x[i] is the rev(i)-th element where rev reverses the lower bitN bits.
	nttNR / inttNR (decimation in frequency) and nttRN / inttRN (decimation in time) do not permute the elements,
	so a pair such as inttNR -> nttRN or nttNR -> inttRN is faster than ntt -> intt.
	ntt = nttNR + bitRev, intt = bitRev + inttRN.

	threads: the same rule as mulVec (see "multi-scalar multiplication" in api.md).
	the parallel-for registered by mcl::ec::setParallelFor is used if any, otherwise cpuN threads of the library
	(cpuN = 1: sequential, cpuN = 0: the number of the processors).

	G is Fr or a group whose elements are multiplied by Fr (G::add(G, G, G), G::sub(G, G, G), G::mul(G, G, Fr)) such as G1.

	the previous implementation (BLS12-381 only, single thread) is mcl/ntt_old.hpp.
*/
#include <mcl/op.hpp>
#include <mcl/gmp_util.hpp>
#include <stdlib.h>
#include <assert.h>

#ifndef MCL_NTT_BLOCK_BYTE
	// the transform of a block of this size is done on one thread at a time (it should be in the L2 cache)
	#define MCL_NTT_BLOCK_BYTE (size_t(1) << 20)
#endif
#ifndef MCL_NTT_STRIP
	// the number of the items (four elements each) of a strip of a pass of two stages (it should be in the L1 cache)
	#define MCL_NTT_STRIP 256
#endif
#ifndef MCL_NTT_PAR_MIN_N
	// the transform is sequential if N is less than this value
	#define MCL_NTT_PAR_MIN_N (size_t(1) << 12)
#endif
#ifndef MCL_NTT_PAR_MIN_CHUNK
	// the min number of the elements of a task of the parallel-for
	#define MCL_NTT_PAR_MIN_CHUNK (size_t(1) << 10)
#endif

namespace mcl {

namespace ntt_local {

// reverse the lower bitN bits of x
inline size_t revBits(size_t x, size_t bitN)
{
	if (bitN == 0) return 0;
	uint64_t v = x;
	v = ((v >> 1) & UINT64_C(0x5555555555555555)) | ((v & UINT64_C(0x5555555555555555)) << 1);
	v = ((v >> 2) & UINT64_C(0x3333333333333333)) | ((v & UINT64_C(0x3333333333333333)) << 2);
	v = ((v >> 4) & UINT64_C(0x0f0f0f0f0f0f0f0f)) | ((v & UINT64_C(0x0f0f0f0f0f0f0f0f)) << 4);
	v = ((v >> 8) & UINT64_C(0x00ff00ff00ff00ff)) | ((v & UINT64_C(0x00ff00ff00ff00ff)) << 8);
	v = ((v >> 16) & UINT64_C(0x0000ffff0000ffff)) | ((v & UINT64_C(0x0000ffff0000ffff)) << 16);
	v = (v >> 32) | (v << 32);
	return size_t(v >> (64 - bitN));
}

// the c-th part of [0, n) split into chunkN parts
inline size_t chunkPos(size_t n, size_t c, size_t chunkN)
{
	return size_t(uint64_t(n) * c / chunkN);
}

inline size_t getChunkN(size_t n, size_t minChunk, size_t nt)
{
	size_t chunkN = n / minChunk;
	if (chunkN > nt) chunkN = nt;
	if (chunkN == 0) chunkN = 1;
	return chunkN;
}

/*
	the butterflies j in [j0, j1) of a block of 2L elements
	lo = the block, hi = lo + L, w[j] = u^j for j < L where u is a primitive 2L-th root of unity
	u^(-j) = -w[L - j] for 0 < j < L
*/
// (a, b) -> (a + b, (a - b) u^j)
template<class G, class Fr>
inline void difFwd(G *lo, G *hi, const Fr *w, size_t j0, size_t j1)
{
	G t;
	if (j0 == 0 && j1 > 0) {
		G::sub(t, lo[0], hi[0]);
		G::add(lo[0], lo[0], hi[0]);
		hi[0] = t;
		j0 = 1;
	}
	for (size_t j = j0; j < j1; j++) {
		G::sub(t, lo[j], hi[j]);
		G::add(lo[j], lo[j], hi[j]);
		G::mul(hi[j], t, w[j]);
	}
}
// (a, b) -> (a + b, (a - b) u^(-j))
template<class G, class Fr>
inline void difInv(G *lo, G *hi, const Fr *w, size_t L, size_t j0, size_t j1)
{
	G t;
	if (j0 == 0 && j1 > 0) {
		G::sub(t, lo[0], hi[0]);
		G::add(lo[0], lo[0], hi[0]);
		hi[0] = t;
		j0 = 1;
	}
	for (size_t j = j0; j < j1; j++) {
		G::sub(t, hi[j], lo[j]);
		G::add(lo[j], lo[j], hi[j]);
		G::mul(hi[j], t, w[L - j]);
	}
}
// (a, b) -> (a + b u^j, a - b u^j)
template<class G, class Fr>
inline void ditFwd(G *lo, G *hi, const Fr *w, size_t j0, size_t j1)
{
	G t;
	if (j0 == 0 && j1 > 0) {
		t = hi[0];
		G::sub(hi[0], lo[0], t);
		G::add(lo[0], lo[0], t);
		j0 = 1;
	}
	for (size_t j = j0; j < j1; j++) {
		G::mul(t, hi[j], w[j]);
		G::sub(hi[j], lo[j], t);
		G::add(lo[j], lo[j], t);
	}
}
// (a, b) -> (a + b u^(-j), a - b u^(-j))
template<class G, class Fr>
inline void ditInv(G *lo, G *hi, const Fr *w, size_t L, size_t j0, size_t j1)
{
	G t;
	if (j0 == 0 && j1 > 0) {
		t = hi[0];
		G::sub(hi[0], lo[0], t);
		G::add(lo[0], lo[0], t);
		j0 = 1;
	}
	for (size_t j = j0; j < j1; j++) {
		G::mul(t, hi[j], w[L - j]);
		G::add(hi[j], lo[j], t);
		G::sub(lo[j], lo[j], t);
	}
}

} // mcl::ntt_local

template<class Fr>
struct Ntt {
private:
	Fr *tbl_; // tbl_[L + j] = (w^(N/(2L)))^j for L = 1, 2, 4, ..., N/2 and j < L
	Fr w_;
	Fr invN_;
	size_t N_;
	size_t bitN_;
	Ntt(const Ntt&);
	void operator=(const Ntt&);

	static inline size_t getBlockBit(size_t elemSize, size_t bitN, size_t nt)
	{
		size_t b = 1;
		while (b < bitN && (elemSize << (b + 1)) <= MCL_NTT_BLOCK_BYTE) b++;
		if (b > bitN) b = bitN;
		if (nt > 1) {
			// at least 4 nt blocks
			size_t need = 2;
			while ((size_t(1) << need) < 4 * nt) need++;
			const size_t minBit = 6;
			if (bitN >= need + minBit) {
				if (b > bitN - need) b = bitN - need;
			} else if (b > minBit) {
				b = minBit < bitN ? minBit : bitN;
			}
		}
		return b;
	}
	enum {
		DifFwd,
		DifInv,
		DitFwd,
		DitInv
	};
	// the butterflies j in [j0, j1) of the block lo of the stage L
	template<class G>
	inline void run(G *lo, size_t L, size_t j0, size_t j1, int mode) const
	{
		const Fr *w = tbl_ + L;
		switch (mode) {
		case DifFwd: ntt_local::difFwd(lo, lo + L, w, j0, j1); break;
		case DifInv: ntt_local::difInv(lo, lo + L, w, L, j0, j1); break;
		case DitFwd: ntt_local::ditFwd(lo, lo + L, w, j0, j1); break;
		default: ntt_local::ditInv(lo, lo + L, w, L, j0, j1); break;
		}
	}
	// the butterflies [begin, end) of the stage L (the t-th butterfly is j = t % L of the block t / L)
	template<class G>
	void runStage(G *x, size_t bitL, size_t begin, size_t end, int mode) const
	{
		const size_t L = size_t(1) << bitL;
		size_t t = begin;
		while (t < end) {
			const size_t j0 = t & (L - 1);
			size_t n = L - j0;
			if (n > end - t) n = end - t;
			run(x + ((t >> bitL) << (bitL + 1)), L, j0, j0 + n, mode);
			t += n;
		}
	}
	/*
		the two stages L = 2^bitL and L/2 in one pass: the items [begin, end) of N/4
		the t-th item is j = t % (L/2) of the block t / (L/2) of 2L elements, and it is the four elements j, j + L/2, j + L, j + 3L/2 of the block,
		which are closed under the two stages. a strip of MCL_NTT_STRIP items is done by both stages while it is in the cache.
	*/
	template<class G>
	void runStage2(G *x, size_t bitL, size_t begin, size_t end, int mode) const
	{
		const size_t L = size_t(1) << bitL;
		const size_t H = L / 2;
		const bool dif = mode == DifFwd || mode == DifInv;
		size_t t = begin;
		while (t < end) {
			const size_t j0 = t & (H - 1);
			size_t n = H - j0;
			if (n > end - t) n = end - t;
			if (n > MCL_NTT_STRIP) n = MCL_NTT_STRIP;
			const size_t j1 = j0 + n;
			G *lo = x + ((t >> (bitL - 1)) << (bitL + 1));
			if (dif) {
				run(lo, L, j0, j1, mode);
				run(lo, L, j0 + H, j1 + H, mode);
				run(lo, H, j0, j1, mode);
				run(lo + L, H, j0, j1, mode);
			} else {
				run(lo, H, j0, j1, mode);
				run(lo + L, H, j0, j1, mode);
				run(lo, L, j0, j1, mode);
				run(lo, L, j0 + H, j1 + H, mode);
			}
			t += n;
		}
	}
	// all the stages of the block x of 2^blockBit elements
	template<class G>
	void runBlock(G *x, size_t blockBit, int mode) const
	{
		const size_t B = size_t(1) << blockBit;
		if (mode == DifFwd || mode == DifInv) {
			for (size_t L = B / 2; L > 0; L >>= 1) {
				for (size_t i = 0; i < B; i += L * 2) {
					run(x + i, L, 0, L, mode);
				}
			}
		} else {
			for (size_t L = 1; L < B; L <<= 1) {
				for (size_t i = 0; i < B; i += L * 2) {
					run(x + i, L, 0, L, mode);
				}
			}
		}
	}
	template<class G>
	struct Arg {
		const Ntt *self;
		G *x;
		const Fr *c;
		const Fr *g;
		size_t bit; // bitL of a stage, blockBit of the blocks
		size_t n; // the number of the items split into chunkN
		size_t chunkN;
		int mode;
	};
	template<class G>
	static void stageTask(size_t begin, size_t end, size_t, void *arg)
	{
		const Arg<G>& a = *(const Arg<G>*)arg;
		for (size_t c = begin; c < end; c++) {
			a.self->runStage(a.x, a.bit, ntt_local::chunkPos(a.n, c, a.chunkN), ntt_local::chunkPos(a.n, c + 1, a.chunkN), a.mode);
		}
	}
	template<class G>
	static void stage2Task(size_t begin, size_t end, size_t, void *arg)
	{
		const Arg<G>& a = *(const Arg<G>*)arg;
		for (size_t c = begin; c < end; c++) {
			a.self->runStage2(a.x, a.bit, ntt_local::chunkPos(a.n, c, a.chunkN), ntt_local::chunkPos(a.n, c + 1, a.chunkN), a.mode);
		}
	}
	template<class G>
	static void blockTask(size_t begin, size_t end, size_t, void *arg)
	{
		const Arg<G>& a = *(const Arg<G>*)arg;
		const size_t b0 = ntt_local::chunkPos(a.n, begin, a.chunkN);
		const size_t b1 = ntt_local::chunkPos(a.n, end, a.chunkN);
		for (size_t b = b0; b < b1; b++) {
			a.self->runBlock(a.x + (b << a.bit), a.bit, a.mode);
		}
	}
	template<class G>
	void transform(G *x, int mode, size_t cpuN) const
	{
		if (bitN_ == 0) return;
		ec::ParallelFor par = ec::getParallelForOrThread(cpuN);
		if (N_ < MCL_NTT_PAR_MIN_N) par = ec::ParallelFor::seq();
		const size_t nt = par.isParallel() ? par.maxThreads : 1;
		const size_t blockBit = getBlockBit(sizeof(G), bitN_, nt);
		Arg<G> a;
		a.self = this;
		a.x = x;
		a.c = 0;
		a.g = 0;
		a.mode = mode;
		const bool dif = mode == DifFwd || mode == DifInv;
		// the stages L >= 2^blockBit of the whole array, (dif: before, dit: after) the blocks
		for (int phase = 0; phase < 2; phase++) {
			if ((phase == 0) == dif) {
				// two stages in one pass, and the last one alone if the number of the stages is odd
				size_t i = blockBit;
				while (i < bitN_) {
					const bool two = i + 1 < bitN_;
					// the (larger) stage of the pass
					a.bit = dif ? bitN_ - 1 - (i - blockBit) : (two ? i + 1 : i);
					a.n = two ? N_ / 4 : N_ / 2;
					a.chunkN = ntt_local::getChunkN(a.n, MCL_NTT_PAR_MIN_CHUNK / (two ? 2 : 1), nt);
					if (a.chunkN == 1) {
						if (two) {
							runStage2(x, a.bit, 0, a.n, mode);
						} else {
							runStage(x, a.bit, 0, a.n, mode);
						}
					} else {
						par.run(two ? stage2Task<G> : stageTask<G>, &a, a.chunkN);
					}
					i += two ? 2 : 1;
				}
			} else {
				a.bit = blockBit;
				a.n = N_ >> blockBit;
				a.chunkN = ntt_local::getChunkN(a.n, 1, 4 * nt);
				if (nt == 1 || a.chunkN == 1) {
					a.chunkN = 1;
					blockTask<G>(0, 1, 0, &a);
				} else {
					par.run(blockTask<G>, &a, a.chunkN);
				}
			}
		}
	}
	// x[i] *= c g^i for i in [begin, end)
	template<class G>
	static void mulPowRange(G *x, const Fr *c, const Fr *g, size_t begin, size_t end)
	{
		if (begin >= end) return;
		if (g == 0) {
			for (size_t i = begin; i < end; i++) {
				G::mul(x[i], x[i], *c);
			}
			return;
		}
		Fr p;
		Fr::pow(p, *g, int64_t(begin));
		if (c) p *= *c;
		for (size_t i = begin; i < end; i++) {
			G::mul(x[i], x[i], p);
			p *= *g;
		}
	}
	template<class G>
	static void mulPowTask(size_t begin, size_t end, size_t, void *arg)
	{
		const Arg<G>& a = *(const Arg<G>*)arg;
		mulPowRange(a.x, a.c, a.g, ntt_local::chunkPos(a.n, begin, a.chunkN), ntt_local::chunkPos(a.n, end, a.chunkN));
	}
	// the bit size of the table of mulPowRev
	static inline size_t getRevLowBit(size_t bitN) { return bitN < 8 ? bitN : 8; }
	// x[i] *= c g^rev(i) for the blocks [begin, end) of 2^lowBit elements
	template<class G>
	void mulPowRevRange(G *x, const Fr *c, const Fr& g, size_t begin, size_t end) const
	{
		if (begin >= end) return;
		const size_t lowBit = getRevLowBit(bitN_);
		const size_t lowN = size_t(1) << lowBit;
		const size_t highBit = bitN_ - lowBit;
		// tbl[j] = g^(rev(j, lowBit) 2^highBit)
		Fr tbl[256]; // 2^getRevLowBit()
		{
			Fr pw[256];
			Fr gp;
			Fr::pow(gp, g, int64_t(1) << highBit);
			pw[0] = 1;
			for (size_t j = 1; j < lowN; j++) {
				Fr::mul(pw[j], pw[j - 1], gp);
			}
			for (size_t j = 0; j < lowN; j++) {
				tbl[j] = pw[ntt_local::revBits(j, lowBit)];
			}
		}
		for (size_t h = begin; h < end; h++) {
			Fr base;
			Fr::pow(base, g, int64_t(ntt_local::revBits(h, highBit)));
			if (c) base *= *c;
			G *p = x + (h << lowBit);
			for (size_t j = 0; j < lowN; j++) {
				Fr t;
				Fr::mul(t, base, tbl[j]);
				G::mul(p[j], p[j], t);
			}
		}
	}
	template<class G>
	static void mulPowRevTask(size_t begin, size_t end, size_t, void *arg)
	{
		const Arg<G>& a = *(const Arg<G>*)arg;
		a.self->mulPowRevRange(a.x, a.c, *a.g, ntt_local::chunkPos(a.n, begin, a.chunkN), ntt_local::chunkPos(a.n, end, a.chunkN));
	}
	template<class G>
	static void bitRevTask(size_t begin, size_t end, size_t, void *arg)
	{
		const Arg<G>& a = *(const Arg<G>*)arg;
		const size_t i0 = ntt_local::chunkPos(a.n, begin, a.chunkN);
		const size_t i1 = ntt_local::chunkPos(a.n, end, a.chunkN);
		for (size_t i = i0; i < i1; i++) {
			const size_t j = ntt_local::revBits(i, a.bit);
			if (i < j) {
				G t = a.x[i];
				a.x[i] = a.x[j];
				a.x[j] = t;
			}
		}
	}
	// split [0, n) into chunks and call task
	template<class G>
	void runChunks(ec::ParallelForTask task, Arg<G>& a, size_t n, size_t minChunk, size_t cpuN) const
	{
		ec::ParallelFor par = ec::getParallelForOrThread(cpuN);
		if (N_ < MCL_NTT_PAR_MIN_N) par = ec::ParallelFor::seq();
		const size_t nt = par.isParallel() ? par.maxThreads : 1;
		a.self = this;
		a.n = n;
		a.chunkN = ntt_local::getChunkN(n, minChunk, nt);
		if (a.chunkN == 1) {
			task(0, 1, 0, &a);
		} else {
			par.run(task, &a, a.chunkN);
		}
	}
	struct TblArg {
		Fr *tbl;
		const Fr *w;
		size_t n;
		size_t chunkN;
	};
	static void tblTask(size_t begin, size_t end, size_t, void *arg)
	{
		const TblArg& a = *(const TblArg*)arg;
		const size_t i0 = ntt_local::chunkPos(a.n, begin, a.chunkN);
		const size_t i1 = ntt_local::chunkPos(a.n, end, a.chunkN);
		if (i0 >= i1) return;
		Fr p;
		Fr::pow(p, *a.w, int64_t(i0));
		for (size_t i = i0; i < i1; i++) {
			a.tbl[i] = p;
			p *= *a.w;
		}
	}
public:
	Ntt()
		: tbl_(0)
		, N_(0)
		, bitN_(0)
	{
	}
	~Ntt()
	{
		clear();
	}
	void clear()
	{
		free(tbl_);
		tbl_ = 0;
		N_ = 0;
		bitN_ = 0;
	}
	/*
		root is a primitive 2^s-th root of unity where s = the max bitN of Fr (r - 1 = 2^s t, t: odd)
		root = q^t where q is the smallest quadratic non-residue
		return s
	*/
	static inline size_t getRoot(Fr& root)
	{
		const mpz_class& r = Fr::getOp().mp;
		mpz_class t = r - 1;
		const mpz_class half = t >> 1;
		size_t s = 0;
		while (!gmp::testBit(t, 0)) {
			t >>= 1;
			s++;
		}
		Fr q = 2;
		for (;;) {
			Fr y;
			Fr::pow(y, q, half);
			if (!y.isOne()) break;
			q += 1;
		}
		Fr::pow(root, q, t);
		return s;
	}
	static inline size_t getMaxBitN()
	{
		Fr root;
		return getRoot(root);
	}
	/*
		N = 2^bitN for bitN <= getMaxBitN()
		return false if N is not supported or the memory is not allocated
		the table of N elements is allocated by malloc
	*/
	bool init(size_t N, size_t cpuN = 1)
	{
		clear();
		if (N == 0 || (N & (N - 1)) != 0) return false;
		size_t bitN = 0;
		while ((size_t(1) << bitN) < N) bitN++;
		Fr root;
		const size_t s = getRoot(root);
		if (bitN > s) return false;
		tbl_ = (Fr*)malloc(sizeof(Fr) * N);
		if (tbl_ == 0) return false;
		N_ = N;
		bitN_ = bitN;
		w_ = root;
		for (size_t i = bitN; i < s; i++) {
			Fr::sqr(w_, w_);
		}
		Fr::inv(invN_, Fr(int64_t(N)));
		tbl_[0] = 1;
		if (N == 1) return true;
		// tbl_[N/2 + j] = w^j
		TblArg a;
		a.tbl = tbl_ + N / 2;
		a.w = &w_;
		a.n = N / 2;
		ec::ParallelFor par = ec::getParallelForOrThread(cpuN);
		if (N < MCL_NTT_PAR_MIN_N) par = ec::ParallelFor::seq();
		a.chunkN = ntt_local::getChunkN(a.n, MCL_NTT_PAR_MIN_CHUNK, par.isParallel() ? par.maxThreads : 1);
		if (a.chunkN == 1) {
			tblTask(0, 1, 0, &a);
		} else {
			par.run(tblTask, &a, a.chunkN);
		}
		for (size_t L = N / 4; L > 0; L >>= 1) {
			for (size_t j = 0; j < L; j++) {
				tbl_[L + j] = tbl_[L * 2 + j * 2];
			}
		}
		return true;
	}
	size_t getN() const { return N_; }
	size_t getBitN() const { return bitN_; }
	// the primitive N-th root of unity
	const Fr& getW() const { return w_; }
	const Fr& getInvN() const { return invN_; }

	// x[i] = sum_j x[j] w^(i j) : natural -> bit-reversed
	template<class G>
	void nttNR(G *x, size_t cpuN = 1) const { transform(x, DifFwd, cpuN); }
	// bit-reversed -> natural
	template<class G>
	void nttRN(G *x, size_t cpuN = 1) const { transform(x, DitFwd, cpuN); }
	// x[i] = (1/N) sum_j x[j] w^(-i j) : natural -> bit-reversed. without 1/N if !scale
	template<class G>
	void inttNR(G *x, size_t cpuN = 1, bool scale = true) const
	{
		transform(x, DifInv, cpuN);
		if (scale) mulPow(x, &invN_, 0, cpuN);
	}
	// bit-reversed -> natural
	template<class G>
	void inttRN(G *x, size_t cpuN = 1, bool scale = true) const
	{
		transform(x, DitInv, cpuN);
		if (scale) mulPow(x, &invN_, 0, cpuN);
	}
	// natural -> natural
	template<class G>
	void ntt(G *x, size_t cpuN = 1) const
	{
		nttNR(x, cpuN);
		bitRev(x, cpuN);
	}
	template<class G>
	void intt(G *x, size_t cpuN = 1) const
	{
		bitRev(x, cpuN);
		inttRN(x, cpuN);
	}
	// x[i] = x[rev(i)]
	template<class G>
	void bitRev(G *x, size_t cpuN = 1) const
	{
		if (bitN_ <= 1) return;
		Arg<G> a;
		a.x = x;
		a.c = 0;
		a.g = 0;
		a.bit = bitN_;
		a.mode = 0;
		runChunks(bitRevTask<G>, a, N_, MCL_NTT_PAR_MIN_CHUNK, cpuN);
	}
	// x[i] *= c g^i (c = 1 if c is null, g = 1 if g is null)
	template<class G>
	void mulPow(G *x, const Fr *c, const Fr *g, size_t cpuN = 1) const
	{
		if (c == 0 && g == 0) return;
		Arg<G> a;
		a.x = x;
		a.c = c;
		a.g = g;
		a.bit = 0;
		a.mode = 0;
		runChunks(mulPowTask<G>, a, N_, MCL_NTT_PAR_MIN_CHUNK, cpuN);
	}
	// x[i] *= c g^rev(i) (c = 1 if c is null) : mulPow for x in the bit-reversed order
	template<class G>
	void mulPowRev(G *x, const Fr *c, const Fr& g, size_t cpuN = 1) const
	{
		Arg<G> a;
		a.x = x;
		a.c = c;
		a.g = &g;
		a.bit = 0;
		a.mode = 0;
		const size_t lowBit = getRevLowBit(bitN_);
		runChunks(mulPowRevTask<G>, a, N_ >> lowBit, MCL_NTT_PAR_MIN_CHUNK >> lowBit, cpuN);
	}
	/*
		x[i] = f(w^i) -> x[i] = f(g w^i) where f is the polynomial of degree < N (natural -> natural)
		inttNR, the multiplication by g^j / N and nttRN
	*/
	template<class G>
	void evalOnCoset(G *x, const Fr& g, size_t cpuN = 1) const
	{
		inttNR(x, cpuN, false);
		mulPowRev(x, &invN_, g, cpuN);
		nttRN(x, cpuN);
	}
};

} // mcl
