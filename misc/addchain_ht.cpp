/*
	exhaustive search of a short addition chain for a small exponent n (<= 128 bits)
	(a part of a chain for an exponent which is a polynomial of the curve parameter z. see addchain_zpoly.py)

	model (head + tail):
	  tail: n = ((t0 << z_1) + d_1) << z_2) + d_2 ... (m additions)
	  head: the shortest star chain which contains all of {t0, d_1, ..., d_m} (found by iterative deepening)
	  cost = (length of head) + sum z_i + m
	This is the same model as addchain_search.cpp (table + windows), but the table is an arbitrary star chain
	(its elements may be large, e.g. 2^16 + 1) and the search is exhaustive for a given bound.
	The windows may overlap (d_i = (r mod 2^z) + j 2^z for j <= maxJ).

	g++ -O3 -march=native -pthread addchain_ht.cpp -o addchain_ht
	./addchain_ht <hex of n> <bound> [maxBit=24] [maxJ=3] [maxM=6] [thread=nproc] [self=1]
	self=1 allows t = (t << z) + t in the tail (`selfmul z` in the output).
	It prints the best chain whose cost <= bound in the same format as addchain_search.cpp.
*/
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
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

struct Head {
	uint32_t a[64];
	const uint32_t *t; // sorted targets (> 1)
	int tn;
	uint32_t maxT;
	int L;
	uint64_t nodeN;
	bool dfs(int i, int idx)
	{
		if (idx == tn) return true;
		const int r = L - i;
		if (r < tn - idx) return false;
		nodeN++;
		const uint32_t cur = a[i];
		if ((uint64_t(cur) << r) < maxT) return false;
		const uint32_t next = t[idx];
		for (int j = i; j >= 0; j--) {
			const uint32_t nx = cur + a[j];
			if (nx > next) continue;
			if ((uint64_t(nx) << (r - 1)) < maxT) break;
			a[i + 1] = nx;
			if (dfs(i + 1, idx + (nx == next))) return true;
		}
		return false;
	}
	// return the min length (<= maxL) of a star chain which contains T, or -1
	int search(const U32Vec& T, int maxL, U32Vec *chain)
	{
		if (T.empty()) return 0;
		t = T.data();
		tn = int(T.size());
		maxT = T.back();
		int lb = 0;
		for (int i = 0; i < tn; i++) lb = std::max(lb, lowerLen(T[i]));
		a[0] = 1;
		for (L = lb; L <= maxL; L++) {
			if (L > 62) break;
			if (dfs(0, 0)) {
				if (chain) {
					// the chain may be shorter than L
					chain->clear();
					for (int i = 0; i <= L; i++) {
						chain->push_back(a[i]);
						if (a[i] == maxT) break;
					}
				}
				return L;
			}
		}
		return -1;
	}
};

struct Term {
	uint32_t d;
	int z;
};

struct Result {
	int cost;
	U32Vec chain;
	uint32_t t0;
	int s0; // the final t0 = (odd r) << s0
	std::vector<Term> terms; // from the lowest
	int tz; // trailing zeros of n
	Result() : cost(1 << 30) {}
};

Uint g_n;
int g_bound, g_maxBit, g_maxJ, g_maxM, g_self;
std::mutex g_mutex;
Result g_best;
std::atomic<int> g_curBound;
std::atomic<uint64_t> g_leafN, g_headN, g_solN;

struct Worker {
	Head head;
	std::map<U32Vec, int> cache; // T -> min length (or -(maxL + 1) if not found within maxL)
	std::vector<Term> terms;
	int tz;
	int headLen(const U32Vec& T, int maxL)
	{
		std::map<U32Vec, int>::iterator it = cache.find(T);
		if (it != cache.end()) {
			if (it->second >= 0) return it->second <= maxL ? it->second : -1;
			if (-(it->second) - 1 >= maxL) return -1;
		}
		g_headN++;
		const int len = head.search(T, maxL, 0);
		cache[T] = len >= 0 ? len : -(maxL + 1);
		return len;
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
			for (int i = 0; i < m; i++) {
				const uint32_t d = terms[i].d;
				if (d == 0) continue; // self
				if (lowerLen(d) > maxL) {
					ok = false;
					break;
				}
				if (d > 1) T.push_back(d);
			}
			if (!ok || lowerLen(uint64_t(t0)) > maxL) continue;
			std::sort(T.begin(), T.end());
			T.erase(std::unique(T.begin(), T.end()), T.end());
			g_leafN++;
			const int len = headLen(T, maxL);
			if (len < 0) continue;
			const int cost = len + (ksum - s) + m;
			g_solN++;
			std::lock_guard<std::mutex> lk(g_mutex);
			if (cost < g_best.cost) {
				g_best.cost = cost;
				head.search(T, len, &g_best.chain);
				g_best.t0 = uint32_t(t0);
				g_best.s0 = s;
				g_best.terms = terms;
				g_best.tz = tz;
				fprintf(stderr, "cost=%d head=%d m=%d\n", cost, len, m);
				// look for a strictly better one from now on
				if (cost - 1 < g_curBound) g_curBound = cost - 1;
			}
		}
	}
	// r is odd
	void rec(Uint r, int ksum)
	{
		const int m = int(terms.size());
		if (ksum + m + lam(r) > g_curBound) return;
		if ((r >> g_maxBit) == 0) leaf(r, ksum);
		if (m >= g_maxM) return;
		if (ksum + m + 1 + lam(r) - 1 > g_curBound) return;
		// the allowed overhead of the head after one more addition
		const int ov = g_curBound - lam(g_n) - (m + 1) + 2;
		if (ov < 0) return;
		const int maxNu = ov >= 5 ? 64 : (1 << ov);
		const int L = lam(r);
		if (g_self) {
			// t = (t << z) + t
			for (int z = 1; z < L; z++) {
				const Uint f = (Uint(1) << z) + 1;
				if (f > r) break;
				if (r % f) continue;
				Term t;
				t.d = 0;
				t.z = z;
				terms.push_back(t);
				rec(r / f, ksum + z);
				terms.pop_back();
			}
		}
		for (int z = 1; z <= L; z++) {
			const Uint base = r & ((Uint(1) << z) - 1);
			if (base >> g_maxBit) break;
			const Uint hi = r >> z;
			for (int j = (hi & 1) ? 0 : 1; j <= g_maxJ; j += 2) {
				if (z >= g_maxBit && j > 0) break;
				const Uint d = base + (Uint(j) << z);
				if (d >> g_maxBit) break;
				if (d >= r) break;
				if (__builtin_popcountll(uint64_t(d)) > maxNu) continue;
				const Uint r2 = (r - d) >> z;
				// r2 is odd
				Term t;
				t.d = uint32_t(d);
				t.z = z;
				terms.push_back(t);
				rec(r2, ksum + z);
				terms.pop_back();
			}
		}
	}
};

struct Job {
	uint32_t d;
	int z;
};

int main(int argc, char *argv[])
{
	if (argc < 3) {
		fprintf(stderr, "addchain_ht <hex of n> <bound> [maxBit=24] [maxJ=3] [maxM=6] [thread=nproc] [self=1]\n");
		return 1;
	}
	g_n = hexToUint(argv[1]);
	g_bound = atoi(argv[2]);
	g_maxBit = argc > 3 ? atoi(argv[3]) : 24;
	g_maxJ = argc > 4 ? atoi(argv[4]) : 3;
	g_maxM = argc > 5 ? atoi(argv[5]) : 6;
	int threadN = argc > 6 ? atoi(argv[6]) : 0;
	g_self = argc > 7 ? atoi(argv[7]) : 1;
	if (threadN <= 0) threadN = (int)std::thread::hardware_concurrency();
	if (g_n < 2 || g_maxBit > 30) {
		fprintf(stderr, "bad parameter\n");
		return 1;
	}
	g_curBound = g_bound;
	const int tz = ctz(g_n);
	const Uint n = g_n >> tz;
	// the first level
	std::vector<Job> jobs;
	{
		const int L = lam(n);
		for (int z = 1; z <= L; z++) {
			const Uint base = n & ((Uint(1) << z) - 1);
			if (base >> g_maxBit) break;
			const Uint hi = n >> z;
			for (int j = (hi & 1) ? 0 : 1; j <= g_maxJ; j += 2) {
				if (z >= g_maxBit && j > 0) break;
				const Uint d = base + (Uint(j) << z);
				if ((d >> g_maxBit) || d >= n) break;
				Job job;
				job.d = uint32_t(d);
				job.z = z;
				jobs.push_back(job);
			}
		}
	}
	if (g_self) {
		for (int z = 1; z < lam(n); z++) {
			const Uint f = (Uint(1) << z) + 1;
			if (n % f) continue;
			Job job;
			job.d = 0;
			job.z = z;
			jobs.push_back(job);
		}
	}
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
				if (t.d) {
					w.rec((n - t.d) >> t.z, tz + t.z);
				} else {
					w.rec(n / ((Uint(1) << t.z) + 1), tz + t.z);
				}
			}
		}));
	}
	for (size_t i = 0; i < th.size(); i++) th[i].join();
	fprintf(stderr, "leaf=%llu head=%llu sol=%llu\n", (unsigned long long)g_leafN.load(), (unsigned long long)g_headN.load(), (unsigned long long)g_solN.load());
	if (g_best.cost > g_bound) {
		printf("none (bound %d)\n", g_bound);
		return 0;
	}
	printf("e %s\n", argv[1]);
	printf("cost %d\n", g_best.cost);
	const U32Vec& c = g_best.chain;
	for (size_t i = 1; i < c.size(); i++) {
		const uint32_t b = c[i] - c[i - 1];
		printf("tbl %u %u %u\n", c[i], b, c[i - 1]);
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
