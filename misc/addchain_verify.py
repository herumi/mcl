#!/usr/bin/env python3
"""
verify the output of addchain_search and count the operations

  ./addchain_search <hex of e> ... > chain.txt
  python3 addchain_verify.py chain.txt
"""
import sys

def main():
	e = None
	v = {1}
	steps = [1]
	S = M = 0
	t = None
	for line in open(sys.argv[1]):
		a = line.split()
		if not a:
			continue
		if a[0] == 'e':
			e = int(a[1], 16)
		elif a[0] == 'tbl':
			y, x1, x2 = int(a[1]), int(a[2]), int(a[3])
			assert x1 in v and x2 in v and x1 + x2 == y, line
			v.add(y)
			if x1 == x2:
				S += 1
			else:
				M += 1
		elif a[0] == 'first':
			t = int(a[1])
			assert t in v, line
		elif a[0] == 'sqrmul':
			n, d = int(a[1]), int(a[2])
			assert n >= 0 and d in v, line
			t = (t << n) + d
			S += n
			M += 1
		elif a[0] == 'sqr':
			n = int(a[1])
			t <<= n
			S += n
		elif a[0] == 'step':
			i, n = int(a[1]), int(a[2])
			t = steps[i] << n
			S += n
			if len(a) == 4:
				t += steps[int(a[3])]
				M += 1
			steps.append(t)
	print('ok' if t == e else 'NG', f'{S}S + {M}M = {S + M}', f'steps={len(steps) - 1}' if len(steps) > 1 else f'tbl={len(v) - 1}')
	return 0 if t == e else 1

if __name__ == '__main__':
	sys.exit(main())
