#!/usr/bin/env python3
"""
verify the output of addchain_search / addchain_ht / addchain_zpoly.py and count the operations

  ./addchain_search <hex of e> ... > chain.txt
  python3 addchain_verify.py chain.txt
"""
import sys

def main():
	e = None
	v = {1}
	S = M = 0
	t = None
	steps = [1] # v_k of 'step i n [j]'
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
		elif a[0] == 'selfmul':
			n = int(a[1])
			assert n >= 1, line
			t = (t << n) + t
			S += n
			M += 1
		elif a[0] == 'sqr':
			n = int(a[1])
			t <<= n
			S += n
		elif a[0] == 'step':
			# v_k = (v_i << n) + v_j
			i, n = int(a[1]), int(a[2])
			assert 0 <= i < len(steps) and n >= 0, line
			t = steps[i] << n
			S += n
			if len(a) > 3:
				j = int(a[3])
				assert 0 <= j < len(steps), line
				t += steps[j]
				M += 1
			else:
				assert n > 0, line
			steps.append(t)
	if len(steps) > 1:
		print('ok' if t == e else 'NG', f'{S}S + {M}M = {S + M}', f'steps={len(steps) - 1}')
		return 0 if t == e else 1
	print('ok' if t == e else 'NG', f'{S}S + {M}M = {S + M}', f'tbl={len(v) - 1}')
	return 0 if t == e else 1

if __name__ == '__main__':
	sys.exit(main())
