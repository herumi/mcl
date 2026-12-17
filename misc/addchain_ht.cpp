/*
	exhaustive search of a short addition chain for a small exponent n (<= 128 bits)
	(a part of a chain for an exponent which is a polynomial of the curve parameter z. see addchain_zpoly.py)

	model (head + tail):
	  tail: n = ((t0 << z_1) + d_1) << z_2) + d_2 ... (m additions)
	  head: the shortest addition chain which contains all of {t0, d_1, ..., d_m} (found by iterative deepening)
	  cost = (length of head) + sum z_i + m
	This is the same model as addchain_search.cpp (table + windows), but the table is an arbitrary addition chain
	(its elements may be large, e.g. 2^16 + 1) and the search is exhaustive for a given bound.
	The windows may overlap (d_i = (r mod 2^z) + j 2^z for j <= maxJ).
	The chain of the min weight is selected among the chains whose cost <= bound.
	  weight = wS S + wM M + wR R
	  S: the number of squarings, M: the number of multiplications,
	  R: the number of runs of squarings (a run is one call of Fp::sqrLoop. A run ends at a value which is used twice or more)
	The default weights are the clocks x 10 of BLS12-381 Fp on Xeon (sqrLoop(n) = 6.3 + 32.5 n, mul = 40).
	wS = wR = 0, wM = 1 selects the chain which has the most squarings.

	g++ -O3 -march=native -pthread addchain_ht.cpp -o addchain_ht
	./addchain_ht <hex of n> <bound> [maxBit=24] [maxJ=3] [maxM=6] [thread=nproc] [self=1] [maxS=0] [star=0] [wS=325] [wM=400] [wR=63]
	self=1 allows t = (t << z) + t in the tail (`selfmul z` in the output).
	maxS > 0 allows z_i to be smaller than the number of the trailing zeros by at most maxS
	(then d_i and the intermediate values of the tail may be even, and z_i may be 0).
	star=1 restricts the head to the star chains (each element is the sum of the previous one and an element).
	SIGTERM / SIGINT stops the search and the best chain so far is printed.
	It prints the best chain whose cost <= bound in the same format as addchain_search.cpp.
	The head of the best chain may be longer than the shortest chain of the table.
*/
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <signal.h>
#include <vector>
#include <string>
#include <map>
#include <algorithm>
#include <thread>
#include <mutex>
#include <atomic>

typedef std::vector<uint32_t> U32Vec;
typedef unsigned __int128 Uint; // n and the intermediate values of the tail

static inline int lam(Uint x)
{
	const uint64_t H = uint64_t(x >> 64);
	return H ? 127 - __builtin_clzll(H) : 63 - __builtin_clzll(uint64_t(x));
}
static inline int ctz(Uint x)
{
	const uint64_t L = uint64_t(x);
	return L ? __builtin_ctzll(L) : 64 + __builtin_ctzll(uint64_t(x >> 64));
}
static Uint hexToUint(const char *p)
{
	Uint x = 0;
	for (; *p; p++) {
		const char c = *p;
		const int v = (c >= '0' && c <= '9') ? c - '0' : (c >= 'a' && c <= 'f') ? c - 'a' + 10 : (c >= 'A' && c <= 'F') ? c - 'A' + 10 : -1;
		if (v < 0) {
			fprintf(stderr, "bad hex\n");
			exit(1);
		}
		x = x * 16 + v;
	}
	return x;
}
static inline int clog2(int x)
{
	int r = 0;
	while ((1 << r) < x) r++;
	return r;
}
// lower bound of l(x): lambda(x) + ceil(log2(nu(x))) (proved for nu(x) <= 16)
static inline int lowerLen(uint64_t x)
{
	int nu = __builtin_popcountll(x);
	if (nu > 16) nu = 16;
	return lam(x) + clog2(nu);
}

volatile sig_atomic_t g_stop; // set by SIGTERM / SIGINT. then the search is not exhaustive
int g_star; // 1: the head is a star chain, 0: the head is a general addition chain

const int INF = 1 << 30;
int g_wS, g_wM, g_wR;

struct Head {
	uint32_t a[64];
	uint8_t ia[64], ib[64]; // a[i] = a[ia[i]] + a[ib[i]] (ia[i] >= ib[i])
	bool isT[64]; // a[i] is a target
	const uint32_t *t; // sorted targets (> 1)
	int tn;
	uint32_t maxT;
	int L;
	uint64_t nodeN;
	uint32_t t0; // see minWeight
	int bestW;
	int bestLen;
	uint32_t bestA[64];
	uint8_t bestIa[64], bestIb[64];
	// the weight of a[1..len]
	int weight(int len) const
	{
		int useN[64];
		for (int i = 0; i <= len; i++) useN[i] = 0;
		for (int i = 1; i <= len; i++) {
			useN[ia[i]]++;
			if (ia[i] != ib[i]) useN[ib[i]]++;
		}
		int S = 0, R = 0;
		for (int i = 1; i <= len; i++) {
			if (ia[i] != ib[i]) continue;
			S++;
			const int k = ia[i];
			// a[i] = 2 a[k] continues the run of a[k] if a[k] is not used by the others
			const bool cont = k > 0 && ia[k] == ib[k] && useN[k] == 1 && !isT[k];
			if (!cont) R++;
			// the first run of the tail continues the run of t0
			if (a[i] == t0 && useN[i] == 0) R--;
		}
		return g_wS * S + g_wM * (len - S) + g_wR * R;
	}
	/*
		find = true: return true if a chain of length L is found
		find = false: look for the chain of the min weight (< bestW) whose length <= L
	*/
	bool dfs(int i, int idx, int dbl, bool find)
	{
		if (idx == tn) {
			if (find) return true;
			const int w = weight(i);
			if (w < bestW) {
				bestW = w;
				bestLen = i;
				memcpy(bestA, a, sizeof(a[0]) * (i + 1));
				memcpy(bestIa, ia, sizeof(ia[0]) * (i + 1));
				memcpy(bestIb, ib, sizeof(ib[0]) * (i + 1));
			}
			return false;
		}
		const int r = L - i;
		if (r < tn - idx) return false;
		if (g_stop) return false;
		nodeN++;
		const uint32_t cur = a[i];
		if ((uint64_t(cur) << r) < maxT) return false;
		if (!find) {
			// the rest steps >= max(tn - idx, ceil(log2(maxT / cur)))
			int rest = tn - idx;
			while ((uint64_t(cur) << rest) < maxT) rest++;
			// -wR: the run of t0
			if (g_wS * dbl + g_wM * (i - dbl) + std::min(g_wS, g_wM) * rest - g_wR >= bestW) return false;
		}
		const uint32_t next = t[idx];
		const int kEnd = g_star ? i : 0;
		for (int k = i; k >= kEnd; k--) {
			const uint32_t ak = a[k];
			if (ak * 2 <= cur) break;
			for (int j = k; j >= 0; j--) {
				const uint32_t nx = ak + a[j];
				if (nx <= cur) break;
				if (nx > next) continue;
				if ((uint64_t(nx) << (r - 1)) < maxT) break;
				a[i + 1] = nx;
				ia[i + 1] = uint8_t(k);
				ib[i + 1] = uint8_t(j);
				isT[i + 1] = nx == next;
				if (dfs(i + 1, idx + (nx == next), dbl + (j == k), find)) return true;
			}
		}
		return false;
	}
	void init(const U32Vec& T)
	{
		t = T.data();
		tn = int(T.size());
		maxT = T.back();
		a[0] = 1;
		isT[0] = false;
	}
	/*
		return the min weight (< limit) of the chains which contain T and whose length <= maxL, or INF
		t0_ != 0 means that the tail begins with the doublings of t0_ and does not use t0_ any more
		chain: (y, a, b) y = a + b
	*/
	int minWeight(const U32Vec& T, int maxL, uint32_t t0_, int limit, U32Vec *chain)
	{
		if (chain) chain->clear();
		if (T.empty()) return 0 < limit ? 0 : INF;
		init(T);
		t0 = t0_;
		L = std::min(maxL, 62);
		bestW = limit;
		bestLen = -1;
		dfs(0, 0, 0, false);
		if (bestLen < 0) return INF;
		if (chain) {
			for (int i = 1; i <= bestLen; i++) {
				chain->push_back(bestA[i]);
				chain->push_back(bestA[bestIa[i]]);
				chain->push_back(bestA[bestIb[i]]);
			}
		}
		return bestW;
	}
	// return the min length (<= maxL) of a chain which contains T, or -1
	int search(const U32Vec& T, int maxL)
	{
		if (T.empty()) return 0;
		init(T);
		int lb = 0;
		for (int i = 0; i < tn; i++) lb = std::max(lb, lowerLen(T[i]));
		for (L = lb; L <= maxL; L++) {
			if (L > 62) break;
			if (dfs(0, 0, 0, true)) return L;
		}
		return -1;
	}
};

struct Term {
	uint32_t d; // 0 means t = (t << z) + t
	int z;
};

struct Choice {
	uint32_t d;
	int z;
	Uint r2;
};

struct Result {
	int cost;
	int W; // weight
	int S; // the number of squarings
	int R; // the number of runs of squarings
	U32Vec chain;
	uint32_t t0;
	int s0; // the final t0 = r << s0
	std::vector<Term> terms; // from the lowest
	int tz; // trailing zeros of n
	Result() : cost(INF), W(INF), S(0), R(0) {}
};

Uint g_n;
int g_bound, g_maxBit, g_maxJ, g_maxM, g_self, g_maxS;
std::mutex g_mutex;
Result g_best;
int g_curBound; // look for the chains whose cost <= g_curBound (= g_bound)
std::atomic<int> g_bestW; // look for the chains whose weight < g_bestW
std::atomic<uint64_t> g_leafN, g_headN, g_solN;

void onSignal(int) { g_stop = 1; }

// r = (r2 << z) + d or r = (r2 << z) + r2
void enumChoices(std::vector<Choice>& out, Uint r, int maxNu)
{
	out.clear();
	const int L = lam(r);
	Choice c;
	if (g_self) {
		for (int z = 1; z < L; z++) {
			const Uint f = (Uint(1) << z) + 1;
			if (f > r) break;
			if (r % f) continue;
			c.d = 0;
			c.z = z;
			c.r2 = r / f;
			out.push_back(c);
		}
	}
	for (int zf = 1; zf <= L; zf++) {
		const Uint base = r & ((Uint(1) << zf) - 1);
		if (base >> g_maxBit) break;
		for (int j = 0; j <= g_maxJ; j++) {
			if (zf >= g_maxBit && j > 0) break;
			const Uint d = base + (Uint(j) << zf);
			if (d == 0) continue;
			if (d >> g_maxBit) break;
			if (d >= r) break;
			const int t = ctz(r - d);
			if (t != zf) continue; // the same d appears at zf = t
			if (__builtin_popcountll(uint64_t(d)) > maxNu) continue;
			c.d = uint32_t(d);
			for (int z = t; z >= 0 && z >= t - g_maxS; z--) {
				c.z = z;
				c.r2 = (r - d) >> z;
				out.push_back(c);
			}
		}
	}
}

struct Worker {
	Head head;
	std::map<U32Vec, int> cache; // T -> min length (or -(maxL + 1) if not found within maxL)
	struct WCache {
		int limit; // searched with this limit
		int W; // the min weight or INF (no chain whose weight < limit)
	};
	std::map<U32Vec, WCache> cacheW; // (T, t0, maxL) -> the min weight
	std::vector<Term> terms;
	std::vector<Choice> choices[64];
	int tz;
	int headLen(const U32Vec& T, int maxL)
	{
		std::map<U32Vec, int>::iterator it = cache.find(T);
		if (it != cache.end()) {
			if (it->second >= 0) return it->second <= maxL ? it->second : -1;
			if (-(it->second) - 1 >= maxL) return -1;
		}
		g_headN++;
		const int len = head.search(T, maxL);
		cache[T] = len >= 0 ? len : -(maxL + 1);
		return len;
	}
	int headMinW(const U32Vec& T, int maxL, uint32_t t0, int limit)
	{
		U32Vec key(T);
		key.push_back(t0);
		key.push_back(uint32_t(maxL));
		std::map<U32Vec, WCache>::iterator it = cacheW.find(key);
		if (it != cacheW.end()) {
			if (it->second.W < INF) return it->second.W < limit ? it->second.W : INF;
			if (it->second.limit >= limit) return INF;
		}
		WCache c;
		c.limit = limit;
		c.W = head.minWeight(T, maxL, t0, limit, 0);
		if (!g_stop) cacheW[key] = c;
		return c.W;
	}
	// the number of runs of the tail (terms and the trailing zeros). s is subtracted from the top z
	int tailRun(int s) const
	{
		const int m = int(terms.size());
		if (m == 0) return tz - s > 0;
		int R = tz > 0;
		for (int i = 0; i < m; i++) {
			const int z = terms[i].z - (i == m - 1 ? s : 0);
			if (z > 0) R++;
		}
		return R;
	}
	void leaf(Uint r, int ksum)
	{
		// t0 = r << s
		const int m = int(terms.size());
		const int zLast = m ? (terms.back().d ? terms.back().z : 0) : tz;
		for (int s = 0; s <= zLast; s++) {
			const Uint t0 = r << s;
			if (t0 >> g_maxBit) break;
			const int maxL = g_curBound - (ksum - s) - m;
			if (maxL < lam(t0)) continue;
			U32Vec T;
			if (t0 > 1) T.push_back(uint32_t(t0));
			bool ok = true;
			bool t0Once = t0 > 1 && s < zLast; // the tail begins with the doublings of t0
			for (int i = 0; i < m; i++) {
				const uint32_t d = terms[i].d;
				if (d == 0) continue; // self
				if (lowerLen(d) > maxL) {
					ok = false;
					break;
				}
				if (d == t0) t0Once = false;
				if (d > 1) T.push_back(d);
			}
			if (!ok || lowerLen(uint64_t(t0)) > maxL) continue;
			std::sort(T.begin(), T.end());
			T.erase(std::unique(T.begin(), T.end()), T.end());
			g_leafN++;
			const int len = headLen(T, maxL);
			if (len < 0) continue;
			g_solN++;
			const int tailS = ksum - s;
			const int tailR = tailRun(s);
			const int tailW = g_wS * tailS + g_wM * m + g_wR * tailR;
			const int limit = g_bestW - tailW;
			if (std::min(g_wS, g_wM) * len - g_wR >= limit) continue;
			const int hw = headMinW(T, maxL, t0Once ? uint32_t(t0) : 0, limit);
			if (hw == INF) continue;
			std::lock_guard<std::mutex> lk(g_mutex);
			const int W = tailW + hw;
			if (W < g_best.W) {
				const int w2 = head.minWeight(T, maxL, t0Once ? uint32_t(t0) : 0, hw + 1, &g_best.chain);
				if (w2 != hw) {
					fprintf(stderr, "ERR head weight %d %d\n", w2, hw);
					exit(1);
				}
				int hS = 0;
				const int hLen = int(g_best.chain.size() / 3);
				for (int i = 0; i < hLen; i++) {
					if (g_best.chain[i * 3 + 1] == g_best.chain[i * 3 + 2]) hS++;
				}
				g_best.cost = hLen + tailS + m;
				g_best.W = W;
				g_best.S = hS + tailS;
				g_best.R = g_wR ? (W - g_wS * g_best.S - g_wM * (g_best.cost - g_best.S)) / g_wR : 0;
				g_best.t0 = uint32_t(t0);
				g_best.s0 = s;
				g_best.terms = terms;
				g_best.tz = tz;
				fprintf(stderr, "W=%d cost=%d (%dS + %dM, %d runs) head=%d m=%d\n", W, g_best.cost, g_best.S, g_best.cost - g_best.S, g_best.R, hLen, m);
				g_bestW = W;
			}
		}
	}
	void rec(Uint r, int ksum)
	{
		const int m = int(terms.size());
		if (g_stop) return;
		if (ksum + m + lam(r) > g_curBound) return;
		// -wR: the run of t0
		if (std::min(g_wS, g_wM) * (ksum + lam(r)) + g_wM * m + g_wR * (tailRun(0) - 1) >= g_bestW) return;
		if ((r >> g_maxBit) == 0) leaf(r, ksum);
		if (m >= g_maxM || m >= 63) return;
		// the allowed overhead of the head after one more addition
		const int ov = g_curBound - lam(g_n) - (m + 1) + 2;
		if (ov < 0) return;
		std::vector<Choice>& cs = choices[m];
		enumChoices(cs, r, ov >= 5 ? 64 : (1 << ov));
		for (size_t i = 0; i < cs.size(); i++) {
			Term t;
			t.d = cs[i].d;
			t.z = cs[i].z;
			terms.push_back(t);
			rec(cs[i].r2, ksum + t.z);
			terms.pop_back();
		}
	}
};

int main(int argc, char *argv[])
{
	if (argc < 3) {
		fprintf(stderr, "addchain_ht <hex of n> <bound> [maxBit=24] [maxJ=3] [maxM=6] [thread=nproc] [self=1] [maxS=0] [star=0] [wS=325] [wM=400] [wR=63]\n");
		return 1;
	}
	g_n = hexToUint(argv[1]);
	g_bound = atoi(argv[2]);
	g_maxBit = argc > 3 ? atoi(argv[3]) : 24;
	g_maxJ = argc > 4 ? atoi(argv[4]) : 3;
	g_maxM = argc > 5 ? atoi(argv[5]) : 6;
	int threadN = argc > 6 ? atoi(argv[6]) : 0;
	g_self = argc > 7 ? atoi(argv[7]) : 1;
	g_maxS = argc > 8 ? atoi(argv[8]) : 0;
	g_star = argc > 9 ? atoi(argv[9]) : 0;
	g_wS = argc > 10 ? atoi(argv[10]) : 325;
	g_wM = argc > 11 ? atoi(argv[11]) : 400;
	g_wR = argc > 12 ? atoi(argv[12]) : 63;
	if (threadN <= 0) threadN = (int)std::thread::hardware_concurrency();
	if (g_n < 2 || g_maxBit > 30) {
		fprintf(stderr, "bad parameter\n");
		return 1;
	}
	g_curBound = g_bound;
	g_bestW = INF;
	signal(SIGTERM, onSignal);
	signal(SIGINT, onSignal);
	const int tz = ctz(g_n);
	const Uint n = g_n >> tz;
	// the first level
	std::vector<Choice> jobs;
	enumChoices(jobs, n, 64);
	{
		Worker w;
		w.tz = tz;
		if ((n >> g_maxBit) == 0) w.leaf(n, tz);
	}
	std::atomic<size_t> pos(0);
	std::vector<std::thread> th;
	for (int i = 0; i < threadN; i++) {
		th.push_back(std::thread([&]() {
			Worker w;
			w.tz = tz;
			for (;;) {
				const size_t idx = pos++;
				if (idx >= jobs.size()) break;
				if (g_maxM < 1) break;
				Term t;
				t.d = jobs[idx].d;
				t.z = jobs[idx].z;
				w.terms.clear();
				w.terms.push_back(t);
				w.rec(jobs[idx].r2, tz + t.z);
			}
		}));
	}
	for (size_t i = 0; i < th.size(); i++) th[i].join();
	fprintf(stderr, "leaf=%llu head=%llu sol=%llu\n", (unsigned long long)g_leafN.load(), (unsigned long long)g_headN.load(), (unsigned long long)g_solN.load());
	if (g_best.cost > g_bound) {
		printf("none (bound %d)%s\n", g_bound, g_stop ? " stopped by a signal" : "");
		return 0;
	}
	printf("e %s\n", argv[1]);
	printf("cost %d\n", g_best.cost);
	printf("note %dS + %dM, %d runs, weight %d (wS=%d wM=%d wR=%d)\n", g_best.S, g_best.cost - g_best.S, g_best.R, g_best.W, g_wS, g_wM, g_wR);
	if (g_stop) printf("note stopped by a signal (the search is not exhaustive)\n");
	const U32Vec& c = g_best.chain;
	for (size_t i = 0; i < c.size(); i += 3) {
		printf("tbl %u %u %u\n", c[i], c[i + 2], c[i + 1]);
	}
	printf("first %u\n", g_best.t0);
	const std::vector<Term>& terms = g_best.terms;
	for (int i = int(terms.size()) - 1; i >= 0; i--) {
		const int z = terms[i].z - (i == int(terms.size()) - 1 ? g_best.s0 : 0);
		if (terms[i].d) {
			printf("sqrmul %d %u\n", z, terms[i].d);
		} else {
			printf("selfmul %d\n", z);
		}
	}
	const int last = terms.empty() ? tz - g_best.s0 : tz;
	if (last > 0) printf("sqr %d\n", last);
	return 0;
}
