/*
	-DMCL_NTT_TEST_SMALL: small blocks and strips, so that the passes of the whole array (one stage and two stages)
	are compared with the naive computation for small N
*/
#ifdef MCL_NTT_TEST_SMALL
	#define MCL_NTT_BLOCK_BYTE 128
	#define MCL_NTT_STRIP 3
#endif
#include <mcl/bn.hpp>
#include <mcl/ntt.hpp>
#include <cybozu/test.hpp>
#include <cybozu/xorshift.hpp>
#include <cybozu/benchmark.hpp>
#include <vector>

using namespace mcl::bn;

typedef mcl::Ntt<Fr> NttFr;
typedef std::vector<Fr> FrVec;

// out[i] = c sum_j in[j] (g u^i)^j
template<class G>
void evalNaive(G *out, const G *in, size_t n, const Fr& u, const Fr& g, const Fr& c)
{
	Fr p = g;
	for (size_t i = 0; i < n; i++) {
		G y = in[0];
		Fr t = p;
		for (size_t j = 1; j < n; j++) {
			G v;
			G::mul(v, in[j], t);
			y += v;
			t *= p;
		}
		G::mul(out[i], y, c);
		p *= u;
	}
}

template<class G>
void permute(G *out, const G *in, size_t bitN)
{
	const size_t n = size_t(1) << bitN;
	for (size_t i = 0; i < n; i++) {
		out[i] = in[mcl::ntt_local::revBits(i, bitN)];
	}
}

template<class G>
void setRand(G& x, cybozu::XorShift& rg, const Fr*)
{
	x.setByCSPRNG(rg);
}

template<class G>
void setRand(G& x, cybozu::XorShift& rg, const G1*)
{
	Fr t;
	t.setByCSPRNG(rg);
	G1 P;
	hashAndMapToG1(P, "abc", 3);
	G1::mul(x, P, t);
}

template<class G>
void testSmall(size_t maxBitN, cybozu::XorShift& rg)
{
	for (size_t bitN = 0; bitN <= maxBitN; bitN++) {
		const size_t n = size_t(1) << bitN;
		NttFr ntt;
		CYBOZU_TEST_ASSERT(ntt.init(n));
		CYBOZU_TEST_EQUAL(ntt.getN(), n);
		const Fr& w = ntt.getW();
		{
			Fr t;
			Fr::pow(t, w, n);
			CYBOZU_TEST_ASSERT(t.isOne());
			if (n > 1) {
				Fr::pow(t, w, n / 2);
				CYBOZU_TEST_EQUAL(t, -1);
			}
		}
		Fr invW, invN;
		Fr::inv(invW, w);
		Fr::inv(invN, Fr(int64_t(n)));
		CYBOZU_TEST_EQUAL(ntt.getInvN(), invN);
		std::vector<G> in(n), ok(n), okR(n), x(n), y(n);
		for (size_t i = 0; i < n; i++) setRand(in[i], rg, (const G*)0);
		// ntt
		evalNaive(&ok[0], &in[0], n, w, 1, 1);
		permute(&okR[0], &ok[0], bitN);
		x = in;
		ntt.ntt(&x[0]);
		CYBOZU_TEST_EQUAL_ARRAY(x, ok, n);
		x = in;
		ntt.nttNR(&x[0]);
		CYBOZU_TEST_EQUAL_ARRAY(x, okR, n);
		permute(&x[0], &in[0], bitN);
		ntt.nttRN(&x[0]);
		CYBOZU_TEST_EQUAL_ARRAY(x, ok, n);
		// bitRev
		x = ok;
		ntt.bitRev(&x[0]);
		CYBOZU_TEST_EQUAL_ARRAY(x, okR, n);
		// the inverses
		x = ok;
		ntt.intt(&x[0]);
		CYBOZU_TEST_EQUAL_ARRAY(x, in, n);
		x = okR;
		ntt.inttRN(&x[0]);
		CYBOZU_TEST_EQUAL_ARRAY(x, in, n);
		x = ok;
		ntt.inttNR(&x[0]);
		permute(&y[0], &in[0], bitN);
		CYBOZU_TEST_EQUAL_ARRAY(x, y, n);
		// intt
		evalNaive(&ok[0], &in[0], n, invW, 1, invN);
		permute(&okR[0], &ok[0], bitN);
		x = in;
		ntt.intt(&x[0]);
		CYBOZU_TEST_EQUAL_ARRAY(x, ok, n);
		x = in;
		ntt.inttNR(&x[0]);
		CYBOZU_TEST_EQUAL_ARRAY(x, okR, n);
		permute(&x[0], &in[0], bitN);
		ntt.inttRN(&x[0]);
		CYBOZU_TEST_EQUAL_ARRAY(x, ok, n);
		// without 1/N
		x = in;
		ntt.inttNR(&x[0], 1, false);
		ntt.mulPow(&x[0], &invN, 0);
		CYBOZU_TEST_EQUAL_ARRAY(x, okR, n);
		// mulPow, mulPowRev
		Fr c, g;
		c.setByCSPRNG(rg);
		g.setByCSPRNG(rg);
		{
			Fr p = c;
			for (size_t i = 0; i < n; i++) {
				G::mul(ok[i], in[i], p);
				p *= g;
			}
			x = in;
			ntt.mulPow(&x[0], &c, &g);
			CYBOZU_TEST_EQUAL_ARRAY(x, ok, n);
			permute(&x[0], &in[0], bitN);
			ntt.mulPowRev(&x[0], &c, g);
			permute(&okR[0], &ok[0], bitN);
			CYBOZU_TEST_EQUAL_ARRAY(x, okR, n);
			p = 1;
			for (size_t i = 0; i < n; i++) {
				G::mul(ok[i], in[i], p);
				p *= g;
			}
			x = in;
			ntt.mulPow(&x[0], 0, &g);
			CYBOZU_TEST_EQUAL_ARRAY(x, ok, n);
			permute(&x[0], &in[0], bitN);
			ntt.mulPowRev(&x[0], 0, g);
			permute(&okR[0], &ok[0], bitN);
			CYBOZU_TEST_EQUAL_ARRAY(x, okR, n);
		}
		// evalOnCoset: in = the coefficients
		evalNaive(&ok[0], &in[0], n, w, g, 1);
		x = in;
		ntt.ntt(&x[0]);
		ntt.evalOnCoset(&x[0], g);
		CYBOZU_TEST_EQUAL_ARRAY(x, ok, n);
	}
}

// compare the parallel version with the sequential one
void testPar(size_t bitN, size_t cpuN, cybozu::XorShift& rg)
{
	const size_t n = size_t(1) << bitN;
	NttFr ntt, ntt1;
	CYBOZU_TEST_ASSERT(ntt.init(n, cpuN));
	CYBOZU_TEST_ASSERT(ntt1.init(n));
	CYBOZU_TEST_EQUAL(ntt.getW(), ntt1.getW());
	FrVec in(n), x, y;
	for (size_t i = 0; i < n; i++) in[i].setByCSPRNG(rg);
	Fr g;
	g.setByCSPRNG(rg);
#define TEST_PAIR(stmt1, stmtN) \
	x = in; y = in; \
	stmt1; stmtN; \
	CYBOZU_TEST_ASSERT(x == y);

	TEST_PAIR(ntt1.ntt(&x[0]), ntt.ntt(&y[0], cpuN))
	TEST_PAIR(ntt1.intt(&x[0]), ntt.intt(&y[0], cpuN))
	TEST_PAIR(ntt1.nttNR(&x[0]), ntt.nttNR(&y[0], cpuN))
	TEST_PAIR(ntt1.nttRN(&x[0]), ntt.nttRN(&y[0], cpuN))
	TEST_PAIR(ntt1.inttNR(&x[0]), ntt.inttNR(&y[0], cpuN))
	TEST_PAIR(ntt1.inttRN(&x[0]), ntt.inttRN(&y[0], cpuN))
	TEST_PAIR(ntt1.mulPow(&x[0], &g, &g), ntt.mulPow(&y[0], &g, &g, cpuN))
	TEST_PAIR(ntt1.mulPowRev(&x[0], &g, g), ntt.mulPowRev(&y[0], &g, g, cpuN))
	TEST_PAIR(ntt1.evalOnCoset(&x[0], g), ntt.evalOnCoset(&y[0], g, cpuN))
#undef TEST_PAIR
	// the round trips
	x = in;
	ntt.nttNR(&x[0], cpuN);
	ntt.inttRN(&x[0], cpuN);
	CYBOZU_TEST_ASSERT(x == in);
	ntt.inttNR(&x[0], cpuN);
	ntt.nttRN(&x[0], cpuN);
	CYBOZU_TEST_ASSERT(x == in);
	// evalOnCoset by g and then by 1/g
	Fr invG;
	Fr::inv(invG, g);
	ntt.evalOnCoset(&x[0], g, cpuN);
	ntt.evalOnCoset(&x[0], invG, cpuN);
	CYBOZU_TEST_ASSERT(x == in);
}

void testCurve(const mcl::CurveParam& cp, const char *name, int q, size_t maxBitN)
{
	printf("curve=%s\n", name);
	initPairing(cp);
	cybozu::XorShift rg;
	Fr root;
	CYBOZU_TEST_EQUAL(NttFr::getRoot(root), maxBitN);
	CYBOZU_TEST_EQUAL(NttFr::getMaxBitN(), maxBitN);
	{
		// root = q^((r - 1) / 2^maxBitN)
		Fr t;
		Fr::pow(t, Fr(q), (Fr::getOp().mp - 1) >> maxBitN);
		CYBOZU_TEST_EQUAL(root, t);
		// the order of root is 2^maxBitN
		t = root;
		for (size_t i = 0; i + 1 < maxBitN; i++) Fr::sqr(t, t);
		CYBOZU_TEST_EQUAL(t, -1);
	}
	{
		NttFr ntt;
		CYBOZU_TEST_ASSERT(!ntt.init(0));
		CYBOZU_TEST_ASSERT(!ntt.init(3));
		CYBOZU_TEST_ASSERT(!ntt.init(12));
#if MCL_SIZEOF_UNIT == 8
		CYBOZU_TEST_ASSERT(!ntt.init(size_t(1) << (maxBitN + 1)));
#endif
	}
	testSmall<Fr>(9, rg);
	testSmall<G1>(5, rg);
	const size_t cpuTbl[] = { 2, 3, 4, 7, 16 };
	for (size_t i = 0; i < CYBOZU_NUM_OF_ARRAY(cpuTbl); i++) {
		for (size_t bitN = 10; bitN <= 17; bitN++) {
			testPar(bitN, cpuTbl[i], rg);
		}
	}
}

CYBOZU_TEST_AUTO(revBits)
{
	const size_t tbl[] = {
		0, 16, 8, 24, 4, 20, 12, 28, 2, 18, 10, 26, 6, 22, 14, 30, 1, 17, 9, 25
	};
	for (size_t i = 0; i < CYBOZU_NUM_OF_ARRAY(tbl); i++) {
		CYBOZU_TEST_EQUAL(mcl::ntt_local::revBits(i, 5), tbl[i]);
	}
	CYBOZU_TEST_EQUAL(mcl::ntt_local::revBits(0, 0), 0u);
	CYBOZU_TEST_EQUAL(mcl::ntt_local::revBits(1, 1), 1u);
	for (size_t bitN = 1; bitN < 30; bitN++) {
		const size_t x = (size_t(0x12345678) * 77 + bitN) & ((size_t(1) << bitN) - 1);
		size_t y = 0;
		for (size_t i = 0; i < bitN; i++) {
			if (x & (size_t(1) << i)) y |= size_t(1) << (bitN - 1 - i);
		}
		CYBOZU_TEST_EQUAL(mcl::ntt_local::revBits(x, bitN), y);
		CYBOZU_TEST_EQUAL(mcl::ntt_local::revBits(y, bitN), x);
	}
}

CYBOZU_TEST_AUTO(ntt)
{
	// MCL_USE_GRUMPKIN = 1 supports only BN_SNARK1 (the curve of MCL_USE_GRUMPKIN = 2 is not tested)
#if MCL_USE_GRUMPKIN == 0
	{
		// r - 1 of mcl::BN254 is 4 * odd
		initPairing(mcl::BN254);
		CYBOZU_TEST_EQUAL(NttFr::getMaxBitN(), 2u);
		NttFr ntt;
		CYBOZU_TEST_ASSERT(ntt.init(4));
		CYBOZU_TEST_ASSERT(!ntt.init(8));
	}
#endif
#if MCL_USE_GRUMPKIN != 2
	testCurve(mcl::BN_SNARK1, "BN_SNARK1", 5, 28);
#endif
#if MCL_USE_GRUMPKIN == 0 && MCL_FP_BIT >= 384
	testCurve(mcl::BLS12_381, "BLS12_381", 5, 32);
#endif
}

#ifdef NDEBUG
CYBOZU_TEST_AUTO(bench)
{
#if MCL_USE_GRUMPKIN == 2
	return;
#endif
	initPairing(mcl::BN_SNARK1);
	for (size_t bitN = 12; bitN <= 20; bitN += 4) {
		const size_t n = size_t(1) << bitN;
		NttFr ntt;
		ntt.init(n);
		FrVec x(n);
		for (size_t i = 0; i < n; i++) x[i] = int64_t(i * i + 3);
		printf("bitN=%zd\n", bitN);
		const int C = bitN <= 16 ? 100 : 5;
		CYBOZU_BENCH_C("nttNR    ", C, ntt.nttNR, &x[0]);
		CYBOZU_BENCH_C("inttRN   ", C, ntt.inttRN, &x[0]);
		CYBOZU_BENCH_C("ntt      ", C, ntt.ntt, &x[0]);
		CYBOZU_BENCH_C("nttNR MT ", C, ntt.nttNR, &x[0], 0);
		CYBOZU_BENCH_C("inttRN MT", C, ntt.inttRN, &x[0], 0);
	}
}
#endif
