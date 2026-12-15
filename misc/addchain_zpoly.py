#!/usr/bin/env python3
"""
search an addition chain of (p-3)/4 by using the polynomial form of p in the curve parameter z

BLS12-381: z = -u, u = 0xd201000000010000, p = (u+1)^2 (u^4 - u^2 + 1)/3 - u
  h = u/2, c0 = (u-8)/12, c1 = 2 c0 + 1, g = 2 c1 + 1 = (u+1)/3
  (p-3)/4 = (g (u+1)(u-1)(u+1) h + c1) h + c0
The chain is a sequence of stages. A stage multiplies the current value by a small (<= 64 bits) integer m
and adds a value which is already in the chain. The chain of each m is searched by addchain_ht
(exhaustive for a given bound in the head + tail model). It selects the chain of the min weight
among the chains whose length <= (the shortest length) + extra.
  weight = wS S + wM M + wR R (S: squarings, M: multiplications, R: runs of squarings = calls of Fp::sqrLoop)

usage:
  g++ -O3 -march=native -pthread addchain_ht.cpp -o addchain_ht
  python3 addchain_zpoly.py [-ht ./addchain_ht] [-work dir] [-o out.txt] [-extra 0] [-w 325,400,63]
The output is in the format `step i n [j]` (v_new = (v_i << n) + v_j, v_0 = 1),
which is src/addchain/BLS12_381_P.txt (the input of src/gen_recip_sqrt.py).
"""
import argparse
import os
import subprocess
import sys

u = 0xd201000000010000
p = (u + 1)**2 * (u**4 - u**2 + 1) // 3 - u
e = (p - 3) // 4
h = u // 2
c0 = (u - 8) // 12
c1 = 2 * c0 + 1
g = 2 * c1 + 1
assert g * 3 == u + 1
assert e == (g * (u + 1) * (u - 1) * (u + 1) * h + c1) * h + c0

# name: (value, maxBit, maxJ, maxM) (the parameters of addchain_ht)
MUL_TBL = {
	'c0': (c0, 10, 3, 6),
	'u+1': (u + 1, 24, 3, 6),
	'u-1': (u - 1, 12, 3, 6),
	'h': (h, 24, 3, 6),
}

# ('mul', name): t = t * m
# ('dbl1',): t = 2 t + 1
# ('save', name): remember t
# ('add', name): t = t + saved value
PLAN = [
	('mul', 'c0'), ('save', 'c0'),
	('dbl1',), ('save', 'c1'),
	('dbl1',),
	('mul', 'u+1'),
	('mul', 'u-1'),
	('mul', 'u+1'),
	('mul', 'h'), ('add', 'c1'),
	('mul', 'h'), ('add', 'c0'),
]

def lowerBound(n):
	nu = min(bin(n).count('1'), 16)
	return n.bit_length() - 1 + (nu - 1).bit_length()

def searchMul(ht, work, name, extra, w):
	"""
	return the file name of the chain of the min weight of MUL_TBL[name]
	(raise the bound until a chain is found, and add extra to the bound)
	"""
	(n, maxBit, maxJ, maxM) = MUL_TBL[name]
	fname = os.path.join(work, '%x.txt' % n)
	if os.path.exists(fname):
		return fname
	def run(bound):
		# thread=0 self=1 maxS=0 star=0
		r = subprocess.run([ht, '%x' % n, str(bound), str(maxBit), str(maxJ), str(maxM), '0', '1', '0', '0'] + [str(x) for x in w], capture_output=True, text=True, check=True)
		assert 'stopped' not in r.stdout
		return r
	bound = lowerBound(n)
	while True:
		r = run(bound)
		if not r.stdout.startswith('none'):
			break
		print('%s: no chain <= %d' % (name, bound), file=sys.stderr)
		bound += 1
	if extra:
		r = run(bound + extra)
	with open(fname, 'w') as f:
		f.write(r.stdout)
	return fname

class Chain:
	"""v[k] = v[i] + v[j]"""
	def __init__(self):
		self.v = [1]
		self.ops = [None]
	def add(self, i, j):
		self.v.append(self.v[i] + self.v[j])
		self.ops.append((i, j))
		return len(self.v) - 1
	def dbl(self, i, n):
		for _ in range(n):
			i = self.add(i, i)
		return i
	def mul(self, fname, base):
		"""apply the chain of fname (the format of addchain_search / addchain_ht) to v[base]"""
		idx = {1: base}
		t = None
		n = None
		for line in open(fname):
			a = line.split()
			if not a:
				continue
			if a[0] == 'e':
				n = int(a[1], 16)
			elif a[0] == 'tbl':
				(y, x1, x2) = map(int, a[1:4])
				assert y == x1 + x2
				idx[y] = self.add(idx[x1], idx[x2])
			elif a[0] == 'first':
				t = idx[int(a[1])]
			elif a[0] == 'sqrmul':
				t = self.add(self.dbl(t, int(a[1])), idx[int(a[2])])
			elif a[0] == 'selfmul':
				t = self.add(self.dbl(t, int(a[1])), t)
			elif a[0] == 'sqr':
				t = self.dbl(t, int(a[1]))
		assert self.v[t] == self.v[base] * n
		return t
	def cost(self):
		S = sum(1 for op in self.ops[1:] if op[0] == op[1])
		return (S, len(self.ops) - 1 - S)
	def toSteps(self):
		"""
		compress the runs of doublings: step i n [j]
		A doubling continues the run of its operand if the operand is not used by the others.
		"""
		N = len(self.v)
		useN = [0] * N
		for op in self.ops[1:]:
			useN[op[0]] += 1
			if op[1] != op[0]:
				useN[op[1]] += 1
		isDbl = [False] + [op[0] == op[1] for op in self.ops[1:]]
		run = {} # index of v (a doubling) -> (index of v of the source, n)
		absorbed = [False] * N # in the middle of a run or merged into an addition
		for k in range(1, N):
			(i, j) = self.ops[k]
			if isDbl[k]:
				if isDbl[i] and useN[i] == 1:
					run[k] = (run[i][0], run[i][1] + 1)
					absorbed[i] = True
				else:
					run[k] = (i, 1)
			else:
				# (v_i << n) + v_j. prefer the longer run
				c = [x for x in (i, j) if isDbl[x] and useN[x] == 1]
				if c:
					absorbed[max(c, key=lambda x: run[x][1])] = True
		steps = []
		m = {0: 0} # index of v -> index of steps
		for k in range(1, N):
			if absorbed[k]:
				continue
			(i, j) = self.ops[k]
			if isDbl[k]:
				steps.append((m[run[k][0]], run[k][1], None))
			else:
				c = [x for x in (i, j) if absorbed[x]]
				if c:
					other = j if c[0] == i else i
					steps.append((m[run[c[0]][0]], run[c[0]][1], m[other]))
				else:
					steps.append((m[i], 0, m[j]))
			m[k] = len(steps)
		return steps

def evalSteps(lines):
	"""independent evaluation of `step i n [j]`. return (the last value, S, M, R)"""
	v = [1]
	S = M = R = 0
	for line in lines:
		a = line.split()
		if not a or a[0] != 'step':
			continue
		x = v[int(a[1])] << int(a[2])
		S += int(a[2])
		if int(a[2]) > 0:
			R += 1
		if len(a) > 3:
			x += v[int(a[3])]
			M += 1
		v.append(x)
	return (v[-1], S, M, R)

def main():
	here = os.path.dirname(os.path.abspath(__file__))
	ap = argparse.ArgumentParser()
	ap.add_argument('-ht', default=os.path.join(here, 'addchain_ht'))
	ap.add_argument('-work', default='addchain_zpoly_work')
	ap.add_argument('-o', default='')
	ap.add_argument('-extra', type=int, default=0, help='search the chains whose length <= the shortest + extra')
	ap.add_argument('-w', default='325,400,63', help='the weights wS,wM,wR')
	ap.add_argument('-eval', default='', help='show the cost of the file of `step` and exit')
	opt = ap.parse_args()
	w = [int(x) for x in opt.w.split(',')]
	assert len(w) == 3
	if opt.eval:
		(x, S, M, R) = evalSteps(open(opt.eval).read().split('\n'))
		print('%s %dS + %dM = %d, %d runs, weight %d' % ('ok' if x == e else 'ERR', S, M, S + M, R, w[0] * S + w[1] * M + w[2] * R))
		return
	os.makedirs(opt.work, exist_ok=True)
	c = Chain()
	t = 0
	saved = {}
	for st in PLAN:
		before = len(c.v)
		if st[0] == 'mul':
			t = c.mul(searchMul(opt.ht, opt.work, st[1], opt.extra, w), t)
		elif st[0] == 'dbl1':
			t = c.add(c.dbl(t, 1), 0)
		elif st[0] == 'save':
			saved[st[1]] = t
			continue
		elif st[0] == 'add':
			t = c.add(t, saved[st[1]])
		print('%-10s %3d ops' % (' '.join(st), len(c.v) - before), file=sys.stderr)
	assert c.v[t] == e and t == len(c.v) - 1
	(S, M) = c.cost()
	out = ['e %x' % e, 'cost %d' % (S + M)]
	out.append('note generated by misc/addchain_zpoly.py (%dS + %dM)' % (S, M))
	out.append('note The decomposition by the polynomial of z follows the chain of #246 by verifyhash.')
	for (i, n, j) in c.toSteps():
		out.append('step %d %d' % (i, n) if j is None else 'step %d %d %d' % (i, n, j))
	(x, S2, M2, R) = evalSteps(out)
	assert x == e and (S2, M2) == (S, M)
	out[2] = 'note generated by misc/addchain_zpoly.py (%dS + %dM, %d runs of squarings)' % (S, M, R)
	print('ok %dS + %dM = %d, %d runs, weight %d, steps=%d' % (S, M, S + M, R, w[0] * S + w[1] * M + w[2] * R, sum(1 for s in out if s.startswith('step'))), file=sys.stderr)
	text = '\n'.join(out) + '\n'
	if opt.o:
		with open(opt.o, 'w') as f:
			f.write(text)
	else:
		sys.stdout.write(text)

if __name__ == '__main__':
	main()
