/*
	search a short addition chain for a fixed exponent e (e.g. (p-3)/4)

	model:
	  S: a set of small integers closed under "each x in S (x != 1) is a sum of two elements of S"
	     (the precomputed table. cost = |S| - 1)
	  e = d_0 2^{k_0} + d_1 2^{k_1} + ... with d_i in S (d_i is odd for i >= 1), k_0 > k_1 > ...
	     t = d_0; t = (t << (k_{i-1} - k_i)) + d_i; ...; t <<= k_last
	     (cost = k_0 squarings + (#terms - 1) multiplications)
	  The windows may overlap (d_i can be larger than 2^{k_{i-1} - k_i}).
	  For a given S, the best decomposition is found by DP over (k, c) where the remaining value is (e >> k) - c.
	  S is searched by simulated annealing.

	g++ -O3 -march=native -pthread -I ../include addchain_search.cpp -o addchain_search
	./addchain_search <hex of e> [sec=60] [maxV=4096] [thread=nproc] [wS=1] [wM=1] [init S (comma separated)]
*/
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <math.h>
#include <vector>
#include <string>
#include <algorithm>
#include <thread>
#include <mutex>
#include <chrono>
#include <cybozu/xorshift.hpp>

typedef std::vector<int> IntVec;

static const int INF = 1000000;

struct Term {
	int k;
	int d;
};

struct Evaluator {
	std::vector<uint8_t> bit; // bit[i] = i-th bit of e
	int L; // bit length of e
	int maxV; // max value of an element of S
	int wS, wM;
	std::vector<int64_t> topv; // e >> k if it is small else -1
	std::vector<int> cur, nxt;
	std::vector<uint8_t> inS;
	std::vector<uint16_t> choice; // for trace
	void init(const std::string& hex, int maxV_, int wS_, int wM_)
	{
		maxV = maxV_;
		wS = wS_;
		wM = wM_;
		bit.clear();
		for (size_t i = 0; i < hex.size(); i++) {
			char c = hex[hex.size() - 1 - i];
			int v = (c >= '0' && c <= '9') ? c - '0' : (c >= 'a' && c <= 'f') ? c - 'a' + 10 : (c >= 'A' && c <= 'F') ? c - 'A' + 10 : -1;
			if (v < 0) {
				fprintf(stderr, "bad hex\n");
				exit(1);
			}
			for (int j = 0; j < 4; j++) bit.push_back((v >> j) & 1);
		}
		while (!bit.empty() && bit.back() == 0) bit.pop_back();
		L = (int)bit.size();
		topv.assign(L + 1, -1);
		for (int k = 0; k <= L; k++) {
			if (L - k > 60) continue;
			int64_t v = 0;
			for (int i = L - 1; i >= k; i--) v = v * 2 + bit[i];
			topv[k] = v;
		}
		cur.assign(maxV * 2 + 2, INF);
		nxt.assign(maxV * 2 + 2, INF);
		inS.assign(maxV + 1, 0);
	}
	static int dictCost(const IntVec& S, const std::vector<uint8_t>& inS, int wS, int wM)
	{
		int c = 0;
		for (size_t i = 0; i < S.size(); i++) {
			int x = S[i];
			if (x == 1) continue;
			c += ((x & 1) == 0 && inS[x / 2]) ? wS : wM;
		}
		return c;
	}
	/*
		S is sorted
		slack: prune states whose cost > (min cost at the same k) + slack (slack < 0 means no pruning)
		return the total cost
	*/
	int eval(const IntVec& S, int slack, std::vector<Term> *trace = 0)
	{
		const int N = maxV * 2 + 2;
		std::fill(inS.begin(), inS.end(), 0);
		IntVec odd;
		for (size_t i = 0; i < S.size(); i++) {
			inS[S[i]] = 1;
			if (S[i] & 1) odd.push_back(S[i]);
		}
		const int dc = dictCost(S, inS, wS, wM);
		if (trace) choice.assign(size_t(L) * N, 0);
		std::fill(cur.begin(), cur.end(), INF);
		cur[0] = 0;
		int hi = 0; // max index of finite cur
		int best = INF, bestK = -1, bestC = -1;
		for (int k = 0; k < L; k++) {
			const int b = bit[k];
			const int64_t top = topv[k];
			int mn = INF;
			for (int c = 0; c <= hi; c++) if (cur[c] < mn) mn = cur[c];
			if (mn >= INF) break;
			const int lim = slack < 0 ? INF - 1 : mn + slack;
			int hi2 = hi;
			for (int c = (b ^ 1); c <= hi; c += 2) { // (e >> k) - c is odd
				const int v = cur[c];
				if (v > lim) continue;
				if (top >= 0 && c > top) break;
				const int nv = v + wM;
				for (size_t i = 0; i < odd.size(); i++) {
					const int d = odd[i];
					if (top >= 0 && top - c - d < 1) break;
					const int nc = c + d;
					if (nv < cur[nc]) {
						cur[nc] = nv;
						if (trace) choice[size_t(k) * N + nc] = uint16_t(d);
						if (nc > hi2) hi2 = nc;
					}
				}
			}
			hi = hi2;
			if (top >= 0) {
				for (int c = 0; c <= hi; c++) {
					if (cur[c] >= INF) continue;
					const int64_t R = top - c;
					if (R < 1) break;
					if (R <= maxV && inS[R]) {
						const int t = wS * k + cur[c];
						if (t < best) {
							best = t;
							bestK = k;
							bestC = c;
						}
					}
				}
			}
			// shift
			int nhi = 0;
			for (int c = b; c <= hi; c += 2) { // (e >> k) - c is even
				const int v = cur[c];
				if (v >= INF) continue;
				const int nc = (c - b) / 2;
				nxt[nc] = v;
				nhi = nc;
			}
			for (int c = 0; c <= hi; c++) cur[c] = INF;
			cur.swap(nxt);
			hi = nhi;
		}
		for (int c = 0; c <= hi; c++) cur[c] = INF;
		if (best >= INF) return INF;
		if (trace) {
			trace->clear();
			int k = bestK, c = bestC;
			Term t;
			t.k = k;
			t.d = int(topv[k] - c);
			trace->push_back(t);
			while (k > 0 || c > 0) {
				const int d = choice[size_t(k) * N + c];
				if (d) {
					t.k = k;
					t.d = d;
					trace->push_back(t);
					c -= d;
				} else {
					k--;
					c = 2 * c + bit[k];
				}
			}
		}
		return best + dc;
	}
	/*
		the same as eval(S, -1) but fast (no trace)
		the states are split by the parity of (e >> k) - c so that the inner loop is vectorized
	*/
	std::vector<uint16_t> fcur, fO, fE;
	int evalFast(const IntVec& S)
	{
		const uint16_t FINF = 60000;
		std::fill(inS.begin(), inS.end(), 0);
		IntVec odd;
		for (size_t i = 0; i < S.size(); i++) {
			inS[S[i]] = 1;
			if (S[i] & 1) odd.push_back(S[i]);
		}
		const int dc = dictCost(S, inS, wS, wM);
		const size_t bufN = maxV * 3 + 64;
		if (fcur.size() < bufN) {
			fcur.resize(bufN);
			fO.resize(bufN);
			fE.resize(bufN);
		}
		const int maxOdd = odd.back();
		int len = 1;
		fcur[0] = 0;
		int best = INF;
		for (int k = 0; k < L; k++) {
			const int b = bit[k];
			const int64_t top = topv[k];
			if (top >= 0 && top < len) len = int(top); // c <= top - 1
			if (len <= 0) break;
			// O[i] = cur[2i + (b^1)], E[i] = cur[2i + b]
			const int nO = (len - (b ^ 1) + 1) / 2;
			const int nE = (len - b + 1) / 2;
			uint16_t *__restrict O = fO.data();
			uint16_t *__restrict E = fE.data();
			const uint16_t *cur = fcur.data();
			for (int i = 0; i < nO; i++) O[i] = cur[2 * i + (b ^ 1)];
			for (int i = 0; i < nE; i++) E[i] = cur[2 * i + b];
			const int maxOff = b ? (maxOdd - 1) / 2 : (maxOdd + 1) / 2;
			const int newE = std::max(nE, nO + maxOff);
			for (int i = nE; i < newE; i++) E[i] = FINF;
			if (top < 0) {
				for (size_t j = 0; j < odd.size(); j++) {
					const int off = b ? (odd[j] - 1) / 2 : (odd[j] + 1) / 2;
					uint16_t *__restrict dst = E + off;
					for (int i = 0; i < nO; i++) {
						const uint16_t v = uint16_t(O[i] + wM);
						dst[i] = v < dst[i] ? v : dst[i];
					}
				}
			} else {
				for (size_t j = 0; j < odd.size(); j++) {
					const int d = odd[j];
					const int off = b ? (d - 1) / 2 : (d + 1) / 2;
					for (int i = 0; i < nO; i++) {
						const int c = 2 * i + (b ^ 1);
						if (top - c - d < 1) break;
						const uint16_t v = uint16_t(O[i] + wM);
						if (v < E[i + off]) E[i + off] = v;
					}
				}
				for (int i = 0; i < nO; i++) {
					const int64_t R = top - (2 * i + (b ^ 1));
					if (R < 1) break;
					if (O[i] < FINF && R <= maxV && inS[R]) best = std::min(best, wS * k + O[i]);
				}
				for (int i = 0; i < newE; i++) {
					const int64_t R = top - (2 * i + b);
					if (R < 1) break;
					if (E[i] < FINF && R <= maxV && inS[R]) best = std::min(best, wS * k + E[i]);
				}
			}
			fcur.swap(fE);
			len = newE;
		}
		if (best >= INF) return INF;
		return best + dc;
	}
};

bool isValid(const IntVec& S, std::vector<uint8_t>& mark)
{
	// S is sorted and S[0] = 1
	if (S.empty() || S[0] != 1) return false;
	for (size_t i = 0; i < S.size(); i++) mark[S[i]] = 1;
	bool ok = true;
	for (size_t i = 1; i < S.size() && ok; i++) {
		const int y = S[i];
		bool found = false;
		for (size_t j = 0; j < i; j++) {
			const int a = S[j];
			if (a * 2 > y) break;
			if (mark[y - a]) {
				found = true;
				break;
			}
		}
		ok = found;
	}
	for (size_t i = 0; i < S.size(); i++) mark[S[i]] = 0;
	return ok;
}

struct Result {
	int cost;
	IntVec S;
	Result() : cost(INF) {}
};

std::mutex g_mutex;
Result g_best;
uint64_t g_evalN;

void worker(int id, const std::string& hex, int maxV, int wS, int wM, double sec, IntVec initS)
{
	Evaluator ev;
	ev.init(hex, maxV, wS, wM);
	const uint64_t seed = uint64_t(std::chrono::steady_clock::now().time_since_epoch().count());
	cybozu::XorShift rg(uint32_t(seed), uint32_t(seed >> 32), uint32_t(id + 1));
	for (int i = 0; i < 16; i++) rg(); // mix the seeds
	std::vector<uint8_t> mark(maxV * 2 + 2, 0);
	const int maxSize = 48;
	const auto begin = std::chrono::steady_clock::now();
	const double T0 = 1.2 * wM, T1 = 0.12 * wM;
	const double roundSec = std::min(sec, 40.0 + 20.0 * (id % 4));
	IntVec S = initS;
	int cost = ev.evalFast(S);
	Result best;
	best.cost = cost;
	best.S = S;
	double roundBegin = 0;
	uint64_t evalN = 0;
	for (uint64_t iter = 0;; iter++) {
		double now = 0;
		if ((iter & 63) == 0) {
			now = std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count();
			if (now >= sec) break;
			if (now - roundBegin >= roundSec) {
				// restart from the best of all threads or the own best
				roundBegin = now;
				std::lock_guard<std::mutex> lk(g_mutex);
				if (best.cost < g_best.cost) g_best = best;
				S = (rg() & 1) ? g_best.S : best.S;
				cost = ev.evalFast(S);
			}
		}
		static thread_local double T = T0;
		if ((iter & 63) == 0) {
			double r = (now - roundBegin) / roundSec;
			if (r > 1) r = 1;
			T = T0 * pow(T1 / T0, r);
		}
		IntVec S2 = S;
		const int mv = int(rg() % 100);
		bool changed = false;
		bool cascade = false;
		if (mv >= 40 && S2.size() > 1) { // remove
			size_t i = 1 + rg() % (S2.size() - 1);
			S2.erase(S2.begin() + i);
			changed = true;
			cascade = mv >= 90; // remove the elements which depend on it too
		}
		if (cascade) {
			while (!isValid(S2, mark)) {
				// remove the first invalid element
				for (size_t i = 0; i < S2.size(); i++) mark[S2[i]] = 1;
				size_t bad = 0;
				for (size_t i = 1; i < S2.size() && bad == 0; i++) {
					const int y = S2[i];
					bool found = false;
					for (size_t j = 0; j < i && S2[j] * 2 <= y; j++) {
						if (mark[y - S2[j]]) {
							found = true;
							break;
						}
					}
					if (!found) bad = i;
				}
				for (size_t i = 0; i < S2.size(); i++) mark[S2[i]] = 0;
				S2.erase(S2.begin() + bad);
			}
		}
		if (mv < 40 || (mv >= 70 && mv < 90)) { // add
			const int addN = (mv < 8) ? 2 : 1;
			bool ok = true;
			for (int j = 0; j < addN && ok; j++) {
				if ((int)S2.size() >= maxSize) {
					ok = false;
					break;
				}
				int x;
				const int r = int(rg() % 8);
				if (r == 0) {
					// an existing element + a small element
					x = S2[rg() % S2.size()] + S2[rg() % std::min<size_t>(S2.size(), 4)];
				} else if (r == 1) {
					x = S2[rg() % S2.size()] * 2;
				} else {
					x = S2[rg() % S2.size()] + S2[rg() % S2.size()];
				}
				if (x > maxV || std::binary_search(S2.begin(), S2.end(), x)) {
					ok = false;
					break;
				}
				S2.insert(std::lower_bound(S2.begin(), S2.end(), x), x);
			}
			if (!ok) continue;
			changed = true;
		}
		if (!changed) continue;
		if (!isValid(S2, mark)) continue;
		const int c2 = ev.evalFast(S2);
		evalN++;
		if (c2 >= INF) continue;
		if (c2 <= cost || rg() * (1.0 / 4294967296.0) < exp((cost - c2) / T)) {
			S.swap(S2);
			cost = c2;
			if (cost < best.cost) {
				best.cost = cost;
				best.S = S;
				std::lock_guard<std::mutex> lk(g_mutex);
				if (best.cost < g_best.cost) {
					g_best = best;
					fprintf(stderr, "[%2d] cost=%d |S|=%zu\n", id, cost, S.size());
				}
			}
		}
	}
	std::lock_guard<std::mutex> lk(g_mutex);
	if (best.cost < g_best.cost) g_best = best;
	g_evalN += evalN;
}

int main(int argc, char *argv[])
{
	if (argc < 2) {
		fprintf(stderr, "addchain_search <hex of e> [sec=60] [maxV=4096] [thread=nproc] [wS=1] [wM=1] [init S]\n");
		return 1;
	}
	const std::string hex = argv[1];
	const double sec = argc > 2 ? atof(argv[2]) : 60;
	const int maxV = argc > 3 ? atoi(argv[3]) : 4096;
	int threadN = argc > 4 ? atoi(argv[4]) : 0;
	const int wS = argc > 5 ? atoi(argv[5]) : 1;
	const int wM = argc > 6 ? atoi(argv[6]) : 1;
	if (threadN <= 0) threadN = (int)std::thread::hardware_concurrency();
	IntVec initS;
	if (argc > 7) {
		const char *p = argv[7];
		while (*p) {
			initS.push_back((int)strtol(p, (char**)&p, 10));
			if (*p == ',') p++;
		}
		std::sort(initS.begin(), initS.end());
	} else {
		initS.push_back(1);
		initS.push_back(2);
		for (int i = 3; i < 32; i += 2) initS.push_back(i);
	}
	{
		std::vector<uint8_t> mark(maxV * 2 + 2, 0);
		if (initS.back() > maxV || !isValid(initS, mark)) {
			fprintf(stderr, "bad init S\n");
			return 1;
		}
	}
	Evaluator ev;
	ev.init(hex, maxV, wS, wM);
	fprintf(stderr, "bitLen=%d init cost=%d (fast %d)\n", ev.L, ev.eval(initS, -1), ev.evalFast(initS));
	g_best.cost = ev.eval(initS, -1);
	g_best.S = initS;
	if (sec > 0) {
		std::vector<std::thread> th;
		for (int i = 0; i < threadN; i++) th.push_back(std::thread(worker, i, hex, maxV, wS, wM, sec, initS));
		for (size_t i = 0; i < th.size(); i++) th[i].join();
		fprintf(stderr, "evalN=%llu\n", (unsigned long long)g_evalN);
	}
	// exact evaluation and output
	std::vector<Term> trace;
	const IntVec& S = g_best.S;
	const int cost = ev.eval(S, -1, &trace);
	if (cost != g_best.cost) fprintf(stderr, "ERR cost mismatch %d %d\n", cost, g_best.cost);
	printf("e %s\n", hex.c_str());
	printf("cost %d\n", cost);
	// table: x = a + b
	for (size_t i = 1; i < S.size(); i++) {
		const int y = S[i];
		int a = -1;
		if ((y & 1) == 0 && std::binary_search(S.begin(), S.end(), y / 2)) {
			a = y / 2;
		} else {
			for (size_t j = 0; j < i; j++) {
				if (std::binary_search(S.begin(), S.begin() + i, y - S[j])) {
					a = S[j];
					break;
				}
			}
		}
		printf("tbl %d %d %d\n", y, a, y - a);
	}
	printf("first %d\n", trace[0].d);
	int k = trace[0].k;
	for (size_t i = 1; i < trace.size(); i++) {
		printf("sqrmul %d %d\n", k - trace[i].k, trace[i].d);
		k = trace[i].k;
	}
	if (k > 0) printf("sqr %d\n", k);
	return 0;
}
