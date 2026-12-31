/*
	the parallel mulVecMT and millerLoopVecMT by the parallel-for registered by mcl::ec::setParallelFor (the windows and the point chunks are the tasks)
	the results must not depend on the number of threads nor on the implementation of the parallel-for
	(a sequential one, a pthread one of this test and mcl::ec::parallelForThread of the library)
*/
#include <cybozu/test.hpp>
#include <cybozu/benchmark.hpp>
#include <cybozu/xorshift.hpp>
#include <cybozu/thread.hpp>
#include <mcl/bn.hpp>
#include <vector>
#include <stdio.h>
#ifndef _WIN32
#include <pthread.h>
#include <unistd.h>
#include <sys/wait.h>
#endif

using namespace mcl::bn;

// the debug build is slow, so the sizes, the numbers of the loops and the numbers of the threads are reduced (and no benchmark)
#ifdef NDEBUG
static const size_t g_rounds = 20;
#else
static const size_t g_rounds = 2;
#endif

// the number of the parts of the test parallel-for
static size_t g_parts = 1;
// the number of the calls of parallelForSeq
static size_t g_seqCalls = 0;

// a sequential parallel-for: task(begin, end, tid) for g_parts parts in the order of tid
static void parallelForSeq(mcl::ec::ParallelForTask task, void *arg, size_t n)
{
	g_seqCalls++;
	size_t nt = g_parts;
	if (nt > n) nt = n;
	if (nt == 0) nt = 1;
	const size_t q = n / nt;
	const size_t r = n % nt;
	for (size_t t = 0; t < nt; t++) {
		const size_t begin = q * t + (t < r ? t : r);
		const size_t end = begin + q + (t < r ? 1 : 0);
		task(begin, end, t, arg);
	}
}

#ifndef _WIN32
struct ThreadArg {
	mcl::ec::ParallelForTask task;
	void *arg;
	size_t begin, end, tid;
};
static void* threadEntry(void *p)
{
	const ThreadArg& a = *(const ThreadArg*)p;
	a.task(a.begin, a.end, a.tid, a.arg);
	return 0;
}
// a parallel-for by pthread: the parts 0, ..., nt - 2 run on new threads and the last one on the caller
static void parallelForThread(mcl::ec::ParallelForTask task, void *arg, size_t n)
{
	size_t nt = g_parts;
	if (nt > n) nt = n;
	if (nt == 0) nt = 1;
	const size_t q = n / nt;
	const size_t r = n % nt;
	std::vector<ThreadArg> args(nt);
	std::vector<pthread_t> th(nt);
	for (size_t t = 0; t < nt; t++) {
		ThreadArg& a = args[t];
		a.task = task;
		a.arg = arg;
		a.begin = q * t + (t < r ? t : r);
		a.end = a.begin + q + (t < r ? 1 : 0);
		a.tid = t;
		if (t + 1 < nt) {
			int ret = pthread_create(&th[t], 0, threadEntry, &a);
			CYBOZU_TEST_EQUAL(ret, 0);
		} else {
			threadEntry(&a);
		}
	}
	for (size_t t = 0; t + 1 < nt; t++) pthread_join(th[t], 0);
}
#endif

CYBOZU_TEST_AUTO(init)
{
#if MCL_USE_GRUMPKIN == 2
	initPairing(mcl::BN382);
#elif MCL_FP_BIT >= 384
	initPairing(mcl::BLS12_381);
#else
	initPairing(mcl::BN_SNARK1);
#endif
	CYBOZU_TEST_ASSERT(mcl::ec::getParallelFor() == 0);
	size_t maxThreads = 0;
	CYBOZU_TEST_ASSERT(mcl::ec::getParallelFor(&maxThreads) == 0);
	CYBOZU_TEST_EQUAL(maxThreads, 1u);
	mcl::ec::setParallelFor(parallelForSeq, 5);
	CYBOZU_TEST_ASSERT(mcl::ec::getParallelFor(&maxThreads) == parallelForSeq);
	CYBOZU_TEST_EQUAL(maxThreads, 5u);
	mcl::ec::setParallelFor(0, 5);
	CYBOZU_TEST_ASSERT(mcl::ec::getParallelFor(&maxThreads) == 0);
	CYBOZU_TEST_EQUAL(maxThreads, 1u);
}

// the points and the scalars with zero points, duplicate points, small and zero scalars and cancellations
template<class G>
void setVec(std::vector<G>& xVec, std::vector<Fr>& yVec, const G& P, size_t n, cybozu::XorShift& rg)
{
	xVec.resize(n);
	yVec.resize(n);
	G Q = P;
	for (size_t i = 0; i < n; i++) {
		G::add(Q, Q, P);
		xVec[i] = Q;
		yVec[i].setByCSPRNG(rg);
		switch (i % 31) {
		case 3: xVec[i].clear(); break;
		case 5: yVec[i].clear(); break;
		case 7: yVec[i] = 1; break;
		case 11: yVec[i] = -1; break;
		case 13: xVec[i] = xVec[i - 1]; yVec[i] = -yVec[i - 1]; break; // cancel
		case 17: xVec[i] = xVec[i - 1]; break; // the same point
		case 19: G::dbl(xVec[i], xVec[i]); xVec[i] += P; break; // not normalized (z != 1)
		case 23: yVec[i] = 0x12345; break;
		default: break;
		}
	}
}

template<class G>
void testPar(const char *name, const G& P, const size_t *nTbl, size_t nTblN)
{
	cybozu::XorShift rg;
	std::vector<G> xVec, yDummy;
	std::vector<Fr> yVec;
	for (size_t ni = 0; ni < nTblN; ni++) {
		const size_t n = nTbl[ni];
		setVec(xVec, yVec, P, n, rg);
		mcl::ec::setParallelFor(0, 0);
		G Q0;
		G::mulVec(Q0, xVec.data(), yVec.data(), n);
#ifdef NDEBUG
		const size_t partsTbl[] = { 1, 2, 3, 7, 64 };
#else
		const size_t partsTbl[] = { 1, 3 };
#endif
		for (size_t pi = 0; pi < CYBOZU_NUM_OF_ARRAY(partsTbl); pi++) {
			g_parts = partsTbl[pi];
			for (int mode = 0; mode < 3; mode++) {
				if (mode == 0) {
					mcl::ec::setParallelFor(parallelForSeq, g_parts);
				} else if (mode == 1) {
#ifdef _WIN32
					continue;
#else
					mcl::ec::setParallelFor(parallelForThread, g_parts);
#endif
				} else {
					mcl::ec::setParallelFor(mcl::ec::parallelForThread, g_parts);
				}
				G Q1;
				G::mulVecMT(Q1, xVec.data(), yVec.data(), n);
				CYBOZU_TEST_EQUAL(Q0, Q1);
				G::mulVecMT(Q1, xVec.data(), yVec.data(), n, 7); // the registered one is used (cpuN is ignored)
				CYBOZU_TEST_EQUAL(Q0, Q1);
				// the bucket size of the argument
				G::mulVecMT(Q1, xVec.data(), yVec.data(), n, 0, 7);
				CYBOZU_TEST_EQUAL(Q0, Q1);
			}
		}
		mcl::ec::setParallelFor(0, 0);
		printf("%s n=%zd ok\n", name, n);
	}
}

template<class G>
void testOddBucketTails(const G& P)
{
	const size_t counts[] = { 1, 5, 6, 9, 10, 17, 18 };
	const size_t sizes[] = { 1537, 8191, 8192, 8193 };
	const mcl::ec::MsmKernel *kernel = G::msmKernel;
	for (size_t si = 0; si < CYBOZU_NUM_OF_ARRAY(sizes); si++) {
		const size_t n = sizes[si];
		std::vector<G> x(n);
		std::vector<Fr> y(n);
		G Q = P;
		Fr sum = 0;
		size_t bucket = 1, left = 0;
		for (size_t i = 0; i < n; i++) {
			if (left == 0) {
				// Five inputs produce three points after level 0, including an odd tail.
				left = si == 0 ? 5 : counts[bucket % CYBOZU_NUM_OF_ARRAY(counts)];
				bucket++;
			}
			left--;
			x[i] = Q;
			y[i] = bucket;
			Fr weight = int(i + 1);
			if (i % 37 == 0) {
				x[i].clear();
			} else {
				if (i % 11 == 0) {
					G::neg(x[i], x[i]);
					Fr::neg(weight, weight);
				}
				sum += weight * y[i];
			}
			Q += P;
		}
		G::normalizeVec(x.data(), x.data(), n);
		G expect, actual;
		G::mul(expect, P, sum);
		for (int mode = 0; mode < 2; mode++) {
			G::setMsmKernel(mode == 0 ? kernel : 0);
			G::mulVecMT(actual, x.data(), y.data(), n, 1, 12);
			CYBOZU_TEST_EQUAL(actual, expect);
		}
	}
	G::setMsmKernel(kernel);
}

CYBOZU_TEST_AUTO(oddBucketTails)
{
	G1 P;
	hashAndMapToG1(P, "odd", 3);
	testOddBucketTails(P);
	G2 Q;
	hashAndMapToG2(Q, "odd", 3);
	testOddBucketTails(Q);
}

CYBOZU_TEST_AUTO(G1)
{
	G1 P;
	hashAndMapToG1(P, "abc", 3);
#ifdef NDEBUG
	const size_t nTbl[] = { 100, 1000, 2048, 4097, 5000, 20000, 70000 };
#else
	const size_t nTbl[] = { 100, 2048, 4097 };
#endif
	testPar("G1", P, nTbl, CYBOZU_NUM_OF_ARRAY(nTbl));
}

CYBOZU_TEST_AUTO(G2)
{
	G2 Q;
	hashAndMapToG2(Q, "abc", 3);
#ifdef NDEBUG
	const size_t nTbl[] = { 100, 1000, 2048, 5000, 20000 };
#else
	const size_t nTbl[] = { 100, 2048 };
#endif
	testPar("G2", Q, nTbl, CYBOZU_NUM_OF_ARRAY(nTbl));
}

/*
	the scalars of skewed sizes (a witness of zkSNARK: almost all are 0, 1 or -1 with a few small or large values):
	mulVec sorts the scalars by the bit size and each window scans only the scalars which have a digit in it (MsmSchedule in src/glv.hpp),
	y > r / 2 is processed as -(r - y) and the points of the zero (split) scalars are not converted.
	the result is compared with the sum of the scalar multiplications.
*/
static void setBitFr(Fr& y, size_t bit, cybozu::XorShift& rg)
{
	if (bit == 0) {
		y.clear();
		return;
	}
	mpz_class v = 1;
	for (size_t i = 1; i < bit; i++) v = (v << 1) | (rg.get32() & 1);
	v %= Fr::getOp().mp;
	y.setMpz(v);
}

static void setSmallVec(std::vector<Fr>& yVec, size_t n, int mode, cybozu::XorShift& rg)
{
	yVec.resize(n);
	const mpz_class& r = Fr::getOp().mp;
	for (size_t i = 0; i < n; i++) {
		Fr& y = yVec[i];
		const uint32_t v = rg.get32() % 1000;
		switch (mode) {
		case 0: y = 0; break;
		case 1: y = 1; break;
		case 2: y = -1; break;
		case 3: y = v < 400 ? 1 : 0; break;
		case 4: // 0 / 1 / -1 and a few random values
			if (v < 500) y = 0; else if (v < 900) y = 1; else if (v < 990) y = -1; else y.setByCSPRNG(rg);
			break;
		case 5: // like the witness of a circuit of bit operations and big integers
			if (v < 550) y = 0;
			else if (v < 940) y = 1;
			else if (v < 960) setBitFr(y, 8, rg);
			else if (v < 965) { setBitFr(y, 8, rg); Fr::neg(y, y); }
			else if (v < 975) setBitFr(y, 32, rg);
			else if (v < 980) setBitFr(y, 64, rg);
			else if (v < 990) setBitFr(y, 128, rg);
			else if (v < 995) y = -1;
			else y.setByCSPRNG(rg);
			break;
		case 6: // small values and one large value
			setBitFr(y, 8, rg);
			if (i == n / 2) y.setByCSPRNG(rg);
			break;
		case 7: // all the bit sizes
			setBitFr(y, i % (Fr::getBitSize() + 1), rg);
			if (i & 256) Fr::neg(y, y);
			break;
		case 8: // the boundaries of the split (2^64) and of the sign (r / 2)
			{
				const mpz_class tbl[] = {
					(mpz_class(1) << 64) - 1, mpz_class(1) << 64, (mpz_class(1) << 64) + 1,
					r - (mpz_class(1) << 64) + 1, r - (mpz_class(1) << 64), r - (mpz_class(1) << 64) - 1,
					(r - 1) / 2, (r + 1) / 2, (r + 3) / 2, r - 1, r - 2, 1, 2, 0,
					(mpz_class(1) << 127) - 1, mpz_class(1) << 127, mpz_class(1) << 128,
				};
				y.setMpz(tbl[(i + v) % CYBOZU_NUM_OF_ARRAY(tbl)]);
			}
			break;
		case 9: y.setByCSPRNG(rg); break; // all the windows scan all the scalars
		// a half of the split scalars are zero (the SIMD kernel is not used if the non-zero ones are few)
		case 12: // 64 bits: b of the split is zero
			setBitFr(y, 64, rg);
			if (v < 500) Fr::neg(y, y);
			break;
		case 13: // 126 bits: less than lambda of G1
			setBitFr(y, 126, rg);
			if (v < 500) Fr::neg(y, y);
			break;
		case 14: // every other scalar is zero
			if (i & 1) y = 0; else y.setByCSPRNG(rg);
			break;
		default: // one non-zero scalar
			y = 0;
			if (i == n - 1) y = (mode & 1) ? -1 : 5;
			break;
		}
	}
}

template<class G>
void testSmallScalar(const char *name, const G& P, const size_t *nTbl, size_t nTblN)
{
	cybozu::XorShift rg;
	std::vector<G> xVec;
	std::vector<Fr> yVec, yTmp;
	for (size_t ni = 0; ni < nTblN; ni++) {
		const size_t n = nTbl[ni];
		setVec(xVec, yTmp, P, n, rg); // with zero points, the same points and non-normalized points
		for (int mode = 0; mode <= 14; mode++) {
			setSmallVec(yVec, n, mode, rg);
			G Q0, Q1, T;
			Q0.clear();
			for (size_t i = 0; i < n; i++) {
				if (yVec[i].isZero()) continue;
				G::mul(T, xVec[i], yVec[i]);
				Q0 += T;
			}
			for (int par = 0; par < 3; par++) {
				if (par == 0) {
					mcl::ec::setParallelFor(0, 0);
				} else if (par == 1) {
					g_parts = 3;
					mcl::ec::setParallelFor(parallelForSeq, g_parts);
				} else {
					mcl::ec::setParallelFor(mcl::ec::parallelForThread, 4);
				}
				G::mulVecMT(Q1, xVec.data(), yVec.data(), n);
				CYBOZU_TEST_EQUAL(Q0, Q1);
				// the bucket size of the argument
				G::mulVecMT(Q1, xVec.data(), yVec.data(), n, 0, 3);
				CYBOZU_TEST_EQUAL(Q0, Q1);
			}
			mcl::ec::setParallelFor(0, 0);
		}
		printf("%s small n=%zd ok\n", name, n);
	}
}

CYBOZU_TEST_AUTO(smallScalarG1)
{
	G1 P;
	hashAndMapToG1(P, "abc", 3);
#ifdef NDEBUG
	const size_t nTbl[] = { 17, 40, 48, 64, 95, 96, 100, 191, 192, 500, 1025, 4096, 5000, 9000 };
#else
	const size_t nTbl[] = { 17, 48, 96, 100, 1025 };
#endif
	testSmallScalar("G1", P, nTbl, CYBOZU_NUM_OF_ARRAY(nTbl));
}

CYBOZU_TEST_AUTO(smallScalarG2)
{
	G2 Q;
	hashAndMapToG2(Q, "abc", 3);
#ifdef NDEBUG
	const size_t nTbl[] = { 20, 48, 64, 100, 128, 1025, 5000 };
#else
	const size_t nTbl[] = { 20, 64, 1025 };
#endif
	testSmallScalar("G2", Q, nTbl, CYBOZU_NUM_OF_ARRAY(nTbl));
}

// GT (GroupMtoA): the generic path without the batch affine addition
CYBOZU_TEST_AUTO(GT)
{
	G1 P;
	G2 Q;
	hashAndMapToG1(P, "abc", 3);
	hashAndMapToG2(Q, "abc", 3);
	GT e;
	pairing(e, P, Q);
	const size_t n = 1100; // n * splitN (4) >= MCL_MSM_PAR_MIN_N
	std::vector<GT> xVec(n);
	std::vector<Fr> yVec(n);
	cybozu::XorShift rg;
	xVec[0] = e;
	for (size_t i = 1; i < n; i++) {
		GT::mul(xVec[i], xVec[i - 1], e);
		yVec[i].setByCSPRNG(rg);
	}
	yVec[0] = 3;
	mcl::ec::setParallelFor(0, 0);
	GT z0, z1;
	GT::powVec(z0, xVec.data(), yVec.data(), n);
#ifdef NDEBUG
	const size_t partsTbl[] = { 1, 3, 8 };
#else
	const size_t partsTbl[] = { 1, 3 };
#endif
	for (size_t pi = 0; pi < CYBOZU_NUM_OF_ARRAY(partsTbl); pi++) {
		g_parts = partsTbl[pi];
		mcl::ec::setParallelFor(parallelForSeq, g_parts);
		GT::powVecMT(z1, xVec.data(), yVec.data(), n);
		CYBOZU_TEST_EQUAL(z0, z1);
		// powVec and powVecMT with cpuN = 1 do not use the registered one
		const size_t calls = g_seqCalls;
		GT::powVec(z1, xVec.data(), yVec.data(), n);
		CYBOZU_TEST_EQUAL(z0, z1);
		GT::powVecMT(z1, xVec.data(), yVec.data(), n, 1);
		CYBOZU_TEST_EQUAL(z0, z1);
		CYBOZU_TEST_EQUAL(g_seqCalls, calls);
#ifndef _WIN32
		mcl::ec::setParallelFor(parallelForThread, g_parts);
		GT::powVecMT(z1, xVec.data(), yVec.data(), n);
		CYBOZU_TEST_EQUAL(z0, z1);
#endif
		mcl::ec::setParallelFor(mcl::ec::parallelForThread, g_parts);
		GT::powVecMT(z1, xVec.data(), yVec.data(), n);
		CYBOZU_TEST_EQUAL(z0, z1);
	}
	// without registration: the threads of the library
	for (size_t cpuN = 0; cpuN < 4; cpuN++) {
		GT::powVecMT(z1, xVec.data(), yVec.data(), n, cpuN);
		CYBOZU_TEST_EQUAL(z0, z1);
	}
	mcl::ec::setParallelFor(0, 0);
}

#ifdef NDEBUG
// a parallel-for violating the contract (tid >= maxThreads, end > n, begin == end): the library must fall back to the sequential one
// (the violation is an assert in the debug build)
static int g_badMode = 0;
static void parallelForBad(mcl::ec::ParallelForTask task, void *arg, size_t n)
{
	switch (g_badMode) {
	case 0: task(0, n, 100, arg); break; // tid >= maxThreads
	case 1: task(0, n + 1, 0, arg); break; // end > n
	case 2: task(0, 0, 0, arg); break; // empty
	default: task(0, n, 0, arg); if (n > 1) task(0, n, 1, arg); break; // the same points twice
	}
}
CYBOZU_TEST_AUTO(badParallelFor)
{
	G1 P;
	hashAndMapToG1(P, "abc", 3);
	const size_t n = 5000;
	cybozu::XorShift rg;
	std::vector<G1> xVec;
	std::vector<Fr> yVec;
	setVec(xVec, yVec, P, n, rg);
	std::vector<G2> Qvec(64);
	for (size_t i = 0; i < Qvec.size(); i++) hashAndMapToG2(Qvec[i], &i, sizeof(i));
	mcl::ec::setParallelFor(0, 0);
	G1 Q0, Q1;
	G1::mulVec(Q0, xVec.data(), yVec.data(), n);
	Fp12 f0, f1;
	millerLoopVec(f0, xVec.data(), Qvec.data(), Qvec.size());
	for (g_badMode = 0; g_badMode < 4; g_badMode++) {
		mcl::ec::setParallelFor(parallelForBad, 4);
		G1::mulVecMT(Q1, xVec.data(), yVec.data(), n);
		CYBOZU_TEST_EQUAL(Q0, Q1);
		millerLoopVecMT(f1, xVec.data(), Qvec.data(), Qvec.size());
		CYBOZU_TEST_EQUAL(f0, f1);
	}
	mcl::ec::setParallelFor(0, 0);
}
#endif

// the library parallel-for: the n tasks are taken one by one (begin + 1 == end) by the threads tid < min(maxThreads, n) and cover [0, n) exactly once
struct CoverCtx {
	size_t n;
	size_t maxThreads;
	std::vector<size_t> count; // [n] how many times i is done
	std::vector<size_t> tidOfPart; // [maxThreads] the number of the tasks of tid
};
// parallelForThread calls task(0, n, 0, arg) once if it is sequential (always if MCL_DONT_USE_THREAD is defined)
static bool isCoverSequential(const CoverCtx& ctx)
{
#ifdef MCL_DONT_USE_THREAD
	(void)ctx;
	return true;
#else
	return ctx.maxThreads <= 1 || ctx.n <= 1;
#endif
}
static void coverTask(size_t begin, size_t end, size_t tid, void *arg)
{
	CoverCtx& ctx = *(CoverCtx*)arg;
	CYBOZU_TEST_ASSERT(begin < end);
	CYBOZU_TEST_ASSERT(end <= ctx.n);
	CYBOZU_TEST_ASSERT(tid < ctx.maxThreads);
	CYBOZU_TEST_ASSERT(tid < ctx.n);
	if (isCoverSequential(ctx)) {
		CYBOZU_TEST_EQUAL(end - begin, ctx.n); // sequential: one call for all
	} else {
		CYBOZU_TEST_EQUAL(end - begin, 1u); // one task at a time
	}
	for (size_t i = begin; i < end; i++) ctx.count[i]++;
	ctx.tidOfPart[tid]++; // tid is used by one thread at a time (the count is not racy)
}
CYBOZU_TEST_AUTO(parallelForThread)
{
#ifdef NDEBUG
	const size_t maxThreadsTbl[] = { 1, 2, 3, 7, 16 };
#else
	const size_t maxThreadsTbl[] = { 1, 3 };
#endif
	const size_t nTbl[] = { 0, 1, 2, 5, 16, 17, 100 };
	for (size_t ti = 0; ti < CYBOZU_NUM_OF_ARRAY(maxThreadsTbl); ti++) {
		const size_t maxThreads = maxThreadsTbl[ti];
		mcl::ec::setParallelFor(mcl::ec::parallelForThread, maxThreads);
		for (size_t ni = 0; ni < CYBOZU_NUM_OF_ARRAY(nTbl); ni++) {
			CoverCtx ctx;
			ctx.n = nTbl[ni];
			ctx.maxThreads = maxThreads;
			ctx.count.resize(ctx.n);
			ctx.tidOfPart.resize(maxThreads);
			mcl::ec::parallelForThread(coverTask, &ctx, ctx.n);
			for (size_t i = 0; i < ctx.n; i++) CYBOZU_TEST_EQUAL(ctx.count[i], 1u);
			// the tasks are taken dynamically, so a thread may get none; the total is n (1 call if sequential)
			size_t parts = 0;
			for (size_t i = 0; i < maxThreads; i++) parts += ctx.tidOfPart[i];
			const size_t expected = isCoverSequential(ctx) ? (ctx.n > 0 ? 1 : 0) : ctx.n;
			CYBOZU_TEST_EQUAL(parts, expected);
		}
	}
	mcl::ec::setParallelFor(0, 0);
}

#if MCL_THREAD_POOL == 1 || (MCL_THREAD_POOL == 2 && !defined(_WIN32))
// the thread pool runs one call at a time: a call during another one runs all its tasks on the caller
struct NestInner {
	size_t n;
	size_t calls;
	bool ok;
};
static void nestInnerTask(size_t begin, size_t end, size_t tid, void *arg)
{
	NestInner& a = *(NestInner*)arg;
	a.calls++;
	a.ok = begin == 0 && end == a.n && tid == 0;
}
struct NestOuter {
	size_t maxThreads;
	std::vector<size_t> ng; // [maxThreads]
};
static void nestOuterTask(size_t begin, size_t end, size_t tid, void *arg)
{
	NestOuter& ctx = *(NestOuter*)arg;
	for (size_t i = begin; i < end; i++) {
		NestInner a;
		a.n = 5;
		a.calls = 0;
		a.ok = false;
		mcl::ec::parallelForThreadN(nestInnerTask, &a, a.n, 4);
		if (a.calls != 1 || !a.ok) ctx.ng[tid]++;
	}
}
CYBOZU_TEST_AUTO(parallelForThreadBusy)
{
	NestOuter ctx;
	ctx.maxThreads = 4;
	ctx.ng.resize(ctx.maxThreads);
	for (int i = 0; i < 100; i++) {
		mcl::ec::parallelForThreadN(nestOuterTask, &ctx, 16, ctx.maxThreads);
	}
	for (size_t i = 0; i < ctx.maxThreads; i++) CYBOZU_TEST_EQUAL(ctx.ng[i], 0u);
}
#endif

struct ConcurrentArg {
	const std::vector<G1> *xVec;
	const std::vector<Fr> *yVec;
	const G1 *expected;
	size_t cpuN;
	int ng;
};
#ifdef _WIN32
static unsigned __stdcall concurrentEntry(void *p)
#else
static void* concurrentEntry(void *p)
#endif
{
	ConcurrentArg& a = *(ConcurrentArg*)p;
	for (size_t i = 0; i < g_rounds; i++) {
		std::vector<G1> xVec = *a.xVec;
		G1 Q;
		G1::mulVecMT(Q, xVec.data(), a.yVec->data(), xVec.size(), a.cpuN);
		if (Q != *a.expected) a.ng++;
	}
	return 0;
}
// mulVecMT from several threads at the same time
// MCL_THREAD_POOL=1 (pthread or the own workers of Windows): one call uses the thread pool of parallelForThread and the others run on their callers while it is busy
// MCL_THREAD_POOL=2 (Windows): all the calls use the thread pool of the OS
// MCL_THREAD_POOL=0: all the calls create their own threads
CYBOZU_TEST_AUTO(mulVecMTconcurrent)
{
	G1 P;
	hashAndMapToG1(P, "abc", 3);
	const size_t n = 3000;
	cybozu::XorShift rg;
	std::vector<G1> xVec;
	std::vector<Fr> yVec;
	setVec(xVec, yVec, P, n, rg);
	mcl::ec::setParallelFor(0, 0);
	G1 Q0;
	G1::mulVec(Q0, xVec.data(), yVec.data(), n);
#ifdef NDEBUG
	const size_t threadN = 4;
#else
	const size_t threadN = 2;
#endif
	ConcurrentArg args[threadN];
	cybozu::thread::ThreadHandle th[threadN];
	for (size_t i = 0; i < threadN; i++) {
		args[i].xVec = &xVec;
		args[i].yVec = &yVec;
		args[i].expected = &Q0;
		args[i].cpuN = 2 + i;
		args[i].ng = 0;
		CYBOZU_TEST_ASSERT(cybozu::thread::Begin(th[i], concurrentEntry, &args[i], 0));
	}
	for (size_t i = 0; i < threadN; i++) {
		cybozu::thread::Join(th[i], cybozu::thread::Infinite);
		CYBOZU_TEST_EQUAL(args[i].ng, 0);
	}
}

#ifndef _WIN32
// the thread pool of parallelForThread is created again in the child of fork
CYBOZU_TEST_AUTO(mulVecMTfork)
{
	G1 P;
	hashAndMapToG1(P, "abc", 3);
	const size_t n = 3000;
	cybozu::XorShift rg;
	std::vector<G1> xVec, xVec2;
	std::vector<Fr> yVec;
	setVec(xVec, yVec, P, n, rg);
	mcl::ec::setParallelFor(0, 0);
	G1 Q0, Q1;
	G1::mulVec(Q0, xVec.data(), yVec.data(), n);
	// the pool has workers before fork
#ifdef NDEBUG
	const size_t cpuN0 = 4, cpuN1 = 8;
#else
	const size_t cpuN0 = 2, cpuN1 = 3;
#endif
	xVec2 = xVec;
	G1::mulVecMT(Q1, xVec2.data(), yVec.data(), n, cpuN0);
	CYBOZU_TEST_EQUAL(Q0, Q1);
	fflush(stdout);
	const pid_t pid = fork();
	CYBOZU_TEST_ASSERT(pid >= 0);
	if (pid == 0) {
		int ret = 0;
#ifdef NDEBUG
		const size_t maxCpuN = 8;
#else
		const size_t maxCpuN = 2;
#endif
		for (size_t cpuN = 2; cpuN <= maxCpuN; cpuN += 3) {
			xVec2 = xVec;
			G1::mulVecMT(Q1, xVec2.data(), yVec.data(), n, cpuN);
			if (Q0 != Q1) ret = 1;
		}
		_exit(ret);
	}
	int status = -1;
	CYBOZU_TEST_EQUAL(waitpid(pid, &status, 0), pid);
	CYBOZU_TEST_ASSERT(WIFEXITED(status));
	CYBOZU_TEST_EQUAL(WEXITSTATUS(status), 0);
	// the pool of the parent is alive
	xVec2 = xVec;
	G1::mulVecMT(Q1, xVec2.data(), yVec.data(), n, cpuN1);
	CYBOZU_TEST_EQUAL(Q0, Q1);
}
#endif

// millerLoopVecMT with the registered parallel-for and with the automatic registration of the library one
CYBOZU_TEST_AUTO(millerLoopVecMT)
{
	const size_t maxN = 100;
	std::vector<G1> Pvec(maxN);
	std::vector<G2> Qvec(maxN);
	std::vector<Fp12> prod(maxN + 1); // prod[m] = prod_{i<m} millerLoop(P[i], Q[i])
	prod[0] = 1;
	for (size_t i = 0; i < maxN; i++) {
		char c = char('a' + (i % 26));
		char buf[2] = { c, char('0' + (i / 26)) };
		hashAndMapToG1(Pvec[i], buf, 2);
		hashAndMapToG2(Qvec[i], buf, 2);
		Fp12 e;
		millerLoop(e, Pvec[i], Qvec[i]);
		Fp12::mul(prod[i + 1], prod[i], e);
	}
	const size_t nTbl[] = { 0, 1, 15, 16, 31, 32, 33, 50, 100 };
#ifdef NDEBUG
	const size_t partsTbl[] = { 1, 2, 3, 5, 7, 16 };
#else
	const size_t partsTbl[] = { 1, 3 };
#endif
	for (size_t pi = 0; pi < CYBOZU_NUM_OF_ARRAY(partsTbl); pi++) {
		g_parts = partsTbl[pi];
		for (int mode = 0; mode < 3; mode++) {
			if (mode == 0) {
				mcl::ec::setParallelFor(parallelForSeq, g_parts);
			} else if (mode == 1) {
#ifdef _WIN32
				continue;
#else
				mcl::ec::setParallelFor(parallelForThread, g_parts);
#endif
			} else {
				mcl::ec::setParallelFor(mcl::ec::parallelForThread, g_parts);
			}
			for (size_t ni = 0; ni < CYBOZU_NUM_OF_ARRAY(nTbl); ni++) {
				const size_t n = nTbl[ni];
				Fp12 f;
				f.clear();
				millerLoopVecMT(f, Pvec.data(), Qvec.data(), n, 123); // cpuN is ignored
				CYBOZU_TEST_EQUAL(f, prod[n]);
			}
		}
	}
	// the non-MT millerLoopVec and millerLoopVecMT with cpuN = 1 do not use the registered parallel-for (initF = true / false)
	for (size_t pi = 0; pi < CYBOZU_NUM_OF_ARRAY(partsTbl); pi++) {
		g_parts = partsTbl[pi];
		mcl::ec::setParallelFor(parallelForSeq, g_parts);
		const size_t calls = g_seqCalls;
		for (size_t ni = 0; ni < CYBOZU_NUM_OF_ARRAY(nTbl); ni++) {
			const size_t n = nTbl[ni];
			Fp12 f;
			f.clear();
			millerLoopVec(f, Pvec.data(), Qvec.data(), n);
			CYBOZU_TEST_EQUAL(f, prod[n]);
			f = prod[1];
			millerLoopVec(f, Pvec.data(), Qvec.data(), n, false);
			CYBOZU_TEST_EQUAL(f, prod[1] * prod[n]);
			f.clear();
			millerLoopVecMT(f, Pvec.data(), Qvec.data(), n, 1);
			CYBOZU_TEST_EQUAL(f, prod[n]);
		}
		CYBOZU_TEST_EQUAL(g_seqCalls, calls);
	}
	// the MT functions with cpuN threads of the library without registration: the registration is not changed
	for (size_t cpuN = 0; cpuN < 4; cpuN++) {
		mcl::ec::setParallelFor(0, 0);
		for (size_t ni = 0; ni < CYBOZU_NUM_OF_ARRAY(nTbl); ni++) {
			const size_t n = nTbl[ni];
			Fp12 f;
			f.clear();
			millerLoopVecMT(f, Pvec.data(), Qvec.data(), n, cpuN);
			CYBOZU_TEST_EQUAL(f, prod[n]);
			CYBOZU_TEST_ASSERT(mcl::ec::getParallelFor() == 0);
		}
	}
	mcl::ec::setParallelFor(0, 0);
}

// mulVecMT / millerLoopVecMT: the registered parallel-for is used (cpuN is ignored) if any and cpuN != 1, the registration is never changed
CYBOZU_TEST_AUTO(mulVecMT)
{
	G1 P;
	hashAndMapToG1(P, "abc", 3);
	const size_t n = 5000; // >= MCL_MSM_PAR_MIN_N (the parallel path)
	cybozu::XorShift rg;
	std::vector<G1> xVec, xVec2;
	std::vector<Fr> yVec;
	setVec(xVec, yVec, P, n, rg);
	mcl::ec::setParallelFor(0, 0);
	G1 Q0, Q1;
	G1::mulVec(Q0, xVec.data(), yVec.data(), n);
	// without registration: mulVecMT with cpuN threads of the library, the registration stays empty
#ifdef NDEBUG
	const size_t cpuNTbl[] = { 0, 1, 2, 3, 16 };
#else
	const size_t cpuNTbl[] = { 1, 2 };
#endif
	for (size_t i = 0; i < CYBOZU_NUM_OF_ARRAY(cpuNTbl); i++) {
		xVec2 = xVec;
		G1::mulVecMT(Q1, xVec2.data(), yVec.data(), n, cpuNTbl[i]);
		CYBOZU_TEST_EQUAL(Q0, Q1);
		CYBOZU_TEST_ASSERT(mcl::ec::getParallelFor() == 0);
	}
	// with registration: the registered one is used and cpuN is ignored if cpuN != 1
	g_parts = 3;
	mcl::ec::setParallelFor(parallelForSeq, g_parts);
	g_seqCalls = 0;
	xVec2 = xVec;
	G1::mulVecMT(Q1, xVec2.data(), yVec.data(), n, 7);
	CYBOZU_TEST_EQUAL(Q0, Q1);
	CYBOZU_TEST_ASSERT(g_seqCalls > 0);
	size_t calls = g_seqCalls;
	G1::mulVecMT(Q1, xVec2.data(), yVec.data(), n); // cpuN = 0
	CYBOZU_TEST_EQUAL(Q0, Q1);
	CYBOZU_TEST_ASSERT(g_seqCalls > calls);
	calls = g_seqCalls;
	// mulVec and mulVecMT with cpuN = 1 are sequential (the registered one is not used)
	G1::mulVec(Q1, xVec2.data(), yVec.data(), n);
	CYBOZU_TEST_EQUAL(Q0, Q1);
	G1::mulVecMT(Q1, xVec2.data(), yVec.data(), n, 1);
	CYBOZU_TEST_EQUAL(Q0, Q1);
	CYBOZU_TEST_EQUAL(g_seqCalls, calls);
	{
		const size_t m = 64;
		std::vector<G2> Qvec(m);
		for (size_t i = 0; i < m; i++) hashAndMapToG2(Qvec[i], &i, sizeof(i));
		Fp12 f1, f2;
		millerLoopVecMT(f1, xVec.data(), Qvec.data(), m, 7);
		CYBOZU_TEST_ASSERT(g_seqCalls > calls);
		calls = g_seqCalls;
		millerLoopVec(f2, xVec.data(), Qvec.data(), m);
		CYBOZU_TEST_EQUAL(f1, f2);
		CYBOZU_TEST_EQUAL(g_seqCalls, calls);
	}
	// without registration: mulVec and millerLoopVec do not call any parallel-for
	mcl::ec::setParallelFor(0, 0);
	calls = g_seqCalls;
	G1::mulVec(Q1, xVec2.data(), yVec.data(), n);
	CYBOZU_TEST_EQUAL(Q0, Q1);
	CYBOZU_TEST_EQUAL(g_seqCalls, calls);
	CYBOZU_TEST_ASSERT(mcl::ec::getParallelFor() == 0);
}

/*
	the kept work buffers of mulVec (src/msm_slot.hpp): the results do not depend on the kept buffers (reused, grown, freed by freeMulVecBuffer)
	and the concurrent calls (more than the number of the slots) do not interfere
*/
struct MulVecThread : cybozu::ThreadBase {
	const G1 *xVec;
	const Fr *yVec;
	size_t n;
	size_t rounds;
	G1 expect;
	size_t errN;
	MulVecThread() : xVec(0), yVec(0), n(0), rounds(0), errN(0) {}
	void threadEntry()
	{
		std::vector<G1> x(xVec, xVec + n);
		for (size_t i = 0; i < rounds; i++) {
			G1 Q;
			G1::mulVecMT(Q, x.data(), yVec, n, 2);
			if (Q != expect) errN++;
			if (i == rounds / 2) mcl::ec::freeMulVecBuffer(); // the buffers of the other threads are kept (in use)
		}
	}
};

CYBOZU_TEST_AUTO(mulVecBuffer)
{
	G1 P;
	hashAndMapToG1(P, "abc", 3);
	cybozu::XorShift rg;
	mcl::ec::setParallelFor(0, 0);
	// the same result by the kept buffer of the previous call, by a grown buffer (n larger) and after freeMulVecBuffer
	// 3000: the first buffers, 300: reuse, 5000: grow, 100: reuse
	const size_t nTbl[] = { 3000, 300, 5000, 100 };
	for (size_t i = 0; i < CYBOZU_NUM_OF_ARRAY(nTbl); i++) {
		const size_t n = nTbl[i];
		std::vector<G1> xVec, xVec2;
		std::vector<Fr> yVec;
		setVec(xVec, yVec, P, n, rg);
		G1 Q0, Q1, Q2;
		G1::mulVec(Q0, xVec.data(), yVec.data(), n);
		xVec2 = xVec;
		G1::mulVecMT(Q1, xVec2.data(), yVec.data(), n, 4);
		CYBOZU_TEST_EQUAL(Q0, Q1);
		mcl::ec::freeMulVecBuffer();
		xVec2 = xVec;
		G1::mulVecMT(Q2, xVec2.data(), yVec.data(), n, 4);
		CYBOZU_TEST_EQUAL(Q0, Q2);
	}
	mcl::ec::freeMulVecBuffer();
	// 12 concurrent calls (9 in the debug build, more than the 8 slots) of mulVecMT with 2 threads each
	{
		const size_t n = 3000;
#ifdef NDEBUG
		const size_t threadN = 12;
#else
		const size_t threadN = 9;
#endif
		std::vector<G1> xVec;
		std::vector<Fr> yVec;
		setVec(xVec, yVec, P, n, rg);
		G1 Q0;
		G1::mulVec(Q0, xVec.data(), yVec.data(), n);
		MulVecThread th[threadN];
		for (size_t i = 0; i < threadN; i++) {
			th[i].xVec = xVec.data();
			th[i].yVec = yVec.data();
			th[i].n = n;
			th[i].rounds = g_rounds;
			th[i].expect = Q0;
			CYBOZU_TEST_ASSERT(th[i].beginThread());
		}
		for (size_t i = 0; i < threadN; i++) {
			th[i].joinThread();
			CYBOZU_TEST_EQUAL(th[i].errN, 0u);
		}
	}
	mcl::ec::freeMulVecBuffer();
}

#if !defined(_WIN32) && defined(NDEBUG)
// z = sum_i y[i] x[i] by mul (y[i] is int64_t if isSigned)
template<class G>
void mulVecIntRef(G& z, const G *x, const uint64_t *y, size_t n, bool isSigned)
{
	z.clear();
	for (size_t i = 0; i < n; i++) {
		uint64_t v = y[i];
		const bool isNeg = isSigned && (v >> 63) != 0;
		if (isNeg) v = uint64_t(0) - v;
		Fr f;
		f.setArray(&v, 1);
		if (isNeg) Fr::neg(f, f);
		G t;
		G::mul(t, x[i], f);
		z += t;
	}
}

template<class G>
void mulVecIntCheck(const G *x, const uint64_t *y, size_t n, bool isSigned)
{
	G ok;
	mulVecIntRef(ok, x, y, n, isSigned);
	const size_t cpuTbl[] = { 1, 2, 4 };
	for (size_t i = 0; i < CYBOZU_NUM_OF_ARRAY(cpuTbl); i++) {
		G z;
		if (isSigned) {
			G::mulVecIntMT(z, x, (const int64_t*)y, n, cpuTbl[i]);
		} else {
			G::mulVecIntMT(z, x, y, n, cpuTbl[i]);
		}
		CYBOZU_TEST_EQUAL(z, ok);
	}
	{
		G z;
		if (isSigned) {
			G::mulVecInt(z, x, (const int64_t*)y, n);
		} else {
			G::mulVecInt(z, x, y, n);
		}
		CYBOZU_TEST_EQUAL(z, ok);
	}
	// the registered parallel-for
	g_parts = 3;
	mcl::ec::setParallelFor(parallelForSeq, g_parts);
	{
		G z;
		G::mulVecIntMT(z, x, y, n, 0);
		if (isSigned) G::mulVecIntMT(z, x, (const int64_t*)y, n, 0);
		CYBOZU_TEST_EQUAL(z, ok);
	}
	mcl::ec::setParallelFor(0, 0);
	// the generic one (without the bucket method of the library)
	if (n <= 200) {
		const typename G::MulVecIntFunc f = G::mulVecIntOpti;
		CYBOZU_TEST_ASSERT(f != 0);
		G::setMulVecIntOpti(0);
		G z;
		G::mulVecIntPar(z, x, y, n, isSigned, mcl::ec::ParallelFor::seq());
		G::setMulVecIntOpti(f);
		CYBOZU_TEST_EQUAL(z, ok);
	}
}

template<class G>
void mulVecIntTest(const G& P)
{
#ifdef NDEBUG
	const size_t nTbl[] = { 0, 1, 2, 3, 15, 16, 17, 63, 64, 65, 127, 128, 129, 300, 1000, 5000 };
#else
	const size_t nTbl[] = { 0, 1, 2, 17, 128, 300 };
#endif
	const size_t maxN = nTbl[CYBOZU_NUM_OF_ARRAY(nTbl) - 1];
	const int bitTbl[] = { 0, 1, 8, 16, 32, 63, 64 };
	cybozu::XorShift rg;
	std::vector<G> x(maxN);
	std::vector<G> xj(maxN); // not normalized
	std::vector<uint64_t> y(maxN);
	G Q = P;
	for (size_t i = 0; i < maxN; i++) {
		G::add(Q, Q, P);
		x[i] = Q;
		xj[i] = Q;
	}
	G::normalizeVec(x.data(), x.data(), maxN);
	if (maxN > 10) {
		x[3].clear(); // the zero point
		xj[3].clear();
		x[7] = x[6]; // the same points
		xj[7] = xj[6];
		G::neg(x[9], x[8]); // P and -P
		G::neg(xj[9], xj[8]);
	}
	for (size_t bi = 0; bi < CYBOZU_NUM_OF_ARRAY(bitTbl); bi++) {
		const int bits = bitTbl[bi];
		for (size_t i = 0; i < maxN; i++) {
			uint64_t v = rg.get64();
			if (bits == 0) {
				v = 0;
			} else if (bits < 64) {
				v &= (uint64_t(1) << bits) - 1;
				// small negative values for the signed test
				if (bits < 63 && (rg.get32() & 1)) v = uint64_t(0) - v;
			}
			y[i] = v;
		}
		for (size_t ni = 0; ni < CYBOZU_NUM_OF_ARRAY(nTbl); ni++) {
			const size_t n = nTbl[ni];
			// the unsigned test of the negated values is the test of large values
			mulVecIntCheck(x.data(), y.data(), n, true);
			if (n <= 300 || bits >= 63) mulVecIntCheck(x.data(), y.data(), n, false);
			if (n <= 300) mulVecIntCheck(xj.data(), y.data(), n, true);
		}
	}
	// the edge values
	{
		const size_t n = 200;
		const uint64_t edgeTbl[] = { 0, 1, uint64_t(-1), uint64_t(1) << 63, (uint64_t(1) << 63) - 1, (uint64_t(1) << 63) + 1, 2, uint64_t(-2) };
		for (size_t i = 0; i < n; i++) y[i] = edgeTbl[i % CYBOZU_NUM_OF_ARRAY(edgeTbl)];
		mulVecIntCheck(x.data(), y.data(), n, true);
		mulVecIntCheck(x.data(), y.data(), n, false);
		// all the values are the same edge value
		for (size_t k = 0; k < CYBOZU_NUM_OF_ARRAY(edgeTbl); k++) {
			for (size_t i = 0; i < n; i++) y[i] = edgeTbl[k];
			mulVecIntCheck(x.data(), y.data(), n, true);
			mulVecIntCheck(x.data(), y.data(), n, false);
		}
		// one large value in many small ones
		for (size_t i = 0; i < n; i++) y[i] = i & 1;
		y[5] = uint64_t(1) << 63;
		y[100] = uint64_t(-3);
		mulVecIntCheck(x.data(), y.data(), n, true);
		mulVecIntCheck(x.data(), y.data(), n, false);
	}
}

CYBOZU_TEST_AUTO(mulVecInt)
{
	G1 P;
	hashAndMapToG1(P, "abc", 3);
	mulVecIntTest(P);
	G2 Q;
	hashAndMapToG2(Q, "abc", 3);
	mulVecIntTest(Q);
}

CYBOZU_TEST_AUTO(bench)
{
	G1 P;
	hashAndMapToG1(P, "abc", 3);
	const size_t n = 1 << 16;
	cybozu::XorShift rg;
	std::vector<G1> xVec(n);
	std::vector<Fr> yVec(n);
	G1 Q = P;
	for (size_t i = 0; i < n; i++) {
		G1::add(Q, Q, P);
		xVec[i] = Q;
		yVec[i].setByCSPRNG(rg);
	}
	G1::normalizeVec(xVec.data(), xVec.data(), n);
	G1 z;
	const int C = 3;
	mcl::ec::setParallelFor(0, 0);
	CYBOZU_BENCH_C("mulVec 1 thread ", C, G1::mulVec, z, xVec.data(), yVec.data(), n);
	const size_t partsTbl[] = { 2, 4, 8, 16 };
	for (size_t pi = 0; pi < CYBOZU_NUM_OF_ARRAY(partsTbl); pi++) {
		g_parts = partsTbl[pi];
		mcl::ec::setParallelFor(parallelForThread, g_parts);
		char buf[64];
		snprintf(buf, sizeof(buf), "mulVec %2zd threads", g_parts);
		CYBOZU_BENCH_C(buf, C, G1::mulVecMT, z, xVec.data(), yVec.data(), n);
		mcl::ec::setParallelFor(mcl::ec::parallelForThread, g_parts);
		snprintf(buf, sizeof(buf), "   lib %2zd threads", g_parts);
		CYBOZU_BENCH_C(buf, C, G1::mulVecMT, z, xVec.data(), yVec.data(), n);
	}
	mcl::ec::setParallelFor(0, 0);
}
#endif
