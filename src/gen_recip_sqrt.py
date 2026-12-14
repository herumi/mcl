# Generate include/mcl/recip_sqrt.hpp : the fixed addition chains of x^((p-3)/4)
# (used by SquareRoot::powRecipSqrt in include/mcl/gmp_util.hpp).
#   python3 src/gen_recip_sqrt.py > include/mcl/recip_sqrt.hpp
# The chains are src/addchain/<the name of the prime in primetbl.py>.txt, which are the outputs of misc/addchain_search.cpp.
#   tbl y a b  : y = a + b (a table of small exponents)
#   first d    : t = d
#   sqrmul n d : t = (t << n) + d
#   sqr n      : t <<= n
#   step i n [j] : v[k] = (v[i] << n) [+ v[j]] (general chain, v[0] = 1)
# The operations to be written are evaluated here and the result must be (p-3)/4,
# so the C++ code has no check.
# Author : MITSUNARI Shigeo(@herumi)
# License : modified new BSD license http://opensource.org/licenses/BSD-3-Clause
import os
import sys
from primetbl import primeTbl

# (the name of the prime in primetbl.py, the suffix of the C++ identifier)
# The order is the id of the chain (1, 2, ...).
chains = [
  ('BN_SNARK1_P', 'BN_SNARK1'),
  ('BLS12_381_P', 'BLS12_381'),
]

# the C++ name of the chain id for the prime (used by src/gen_prime_tbl.py)
def getChainName(primeName):
  for (prime, name) in chains:
    if prime == primeName:
      return f'chain{name}'
  return 'chainNone'

def load(fname):
  tbl = []  # (y, a, b)
  first = None
  seq = []  # (n, d) : d = None means no multiplication
  steps = []  # (i, n, j) : general chain steps (j = None means no mul)
  note = None
  for line in open(fname):
    a = line.split()
    if not a:
      continue
    if a[0] == 'tbl':
      tbl.append((int(a[1]), int(a[2]), int(a[3])))
    elif a[0] == 'first':
      first = int(a[1])
    elif a[0] == 'sqrmul':
      seq.append((int(a[1]), int(a[2])))
    elif a[0] == 'sqr':
      seq.append((int(a[1]), None))
    elif a[0] == 'step':
      steps.append((int(a[1]), int(a[2]), int(a[3]) if len(a) == 4 else None))
    elif a[0] == 'note':
      note = line.split(None, 1)[1].strip()
  return tbl, first, seq, steps, note

"""
  make the list of the operations
    ('sqr', y, x, n)    : y = x << n (n >= 1)
    ('mul', y, a, b)    : y = a + b
    ('set', first)      : t = first
    ('setmul', a, b)    : t = a + b
    ('sqrmul', n, d)    : t = (t << n) + d (n >= 1)
    ('tmul', d)         : t = t + d
    ('last', n)         : x = t << n (n >= 0)
  The names y, x, a, b, d are the exponents (1 is the input).
  A run of doublings is merged into one 'sqr' if the intermediate values are not used elsewhere.
"""
def makeOps(tbl, first, seq):
  useTbl = {}
  useSeq = {first}
  for (y, a, b) in tbl:
    useTbl[a] = useTbl.get(a, 0) + 1
    if a != b:
      useTbl[b] = useTbl.get(b, 0) + 1
  for (n, d) in seq:
    if d is not None:
      useSeq.add(d)
  ops = []
  pending = {}  # y -> (base, n) : y = base << n is not computed yet
  for (y, a, b) in tbl:
    if a == b:
      base, n = pending.pop(a, (a, 0))
      n += 1
      if useTbl.get(y, 0) == 1 and y not in useSeq and any(a2 == y and b2 == y for (_, a2, b2) in tbl):
        pending[y] = (base, n)  # y is used only to make 2y
      else:
        ops.append(('sqr', y, base, n))
    else:
      ops.append(('mul', y, a, b))
  assert not pending
  seq = list(seq)
  last = 0
  if seq and seq[-1][1] is None:
    last = seq.pop()[0]
  if seq and seq[0][0] == 0:
    ops.append(('setmul', first, seq.pop(0)[1]))
  else:
    ops.append(('set', first))
  for (n, d) in seq:
    assert d is not None
    if n == 0:
      ops.append(('tmul', d))
    else:
      ops.append(('sqrmul', n, d))
  ops.append(('last', last))
  return ops

# return (the exponent, the number of squarings, the number of multiplications)
def evalOps(ops):
  S = M = 0
  known = {1}
  t = None
  x = None
  for op in ops:
    if op[0] == 'sqr':
      _, y, src, n = op
      assert src in known and y not in known and n >= 1 and y == src << n
      known.add(y)
      S += n
    elif op[0] == 'mul':
      _, y, a, b = op
      assert a in known and b in known and y not in known and y == a + b
      known.add(y)
      M += 1
    elif op[0] == 'set':
      assert t is None and op[1] in known
      t = op[1]
    elif op[0] == 'setmul':
      assert t is None and op[1] in known and op[2] in known
      t = op[1] + op[2]
      M += 1
    elif op[0] == 'sqrmul':
      _, n, d = op
      assert n >= 1 and d in known
      t = (t << n) + d
      S += n
      M += 1
    elif op[0] == 'tmul':
      assert op[1] in known
      t += op[1]
      M += 1
    elif op[0] == 'last':
      assert x is None
      x = t << op[1]
      S += op[1]
  return x, S, M

def var(v):
  return 'a' if v == 1 else f'x{v}'

def putFunc(name, p, ops, S, M):
  print('/*')
  print(f'\tx = a^((p-3)/4) for p = 0x{p:x}')
  print(f'\t{S}S + {M}M = {S + M}')
  print('*/')
  print('template<class Fp>')
  print(f'void pow{name}(Fp& x, const Fp& a)')
  print('{')
  names = [var(op[1]) for op in ops if op[0] in ('sqr', 'mul')] + ['t']
  for i in range(0, len(names), 12):
    print('\tFp ' + ', '.join(names[i:i + 12]) + ';')
  cur = []
  def flush():
    if cur:
      print('\t' + ' '.join(cur))
      del cur[:]
  for op in ops:
    if op[0] == 'sqrmul':
      if op[1] == 1:
        cur.append(f'Fp::sqr(t, t); t *= {var(op[2])};')
      else:
        cur.append(f'sqrMul(t, {op[1]}, {var(op[2])});')
      if len(cur) == 4:
        flush()
      continue
    flush()
    if op[0] == 'sqr':
      _, y, src, n = op
      if n == 1:
        print(f'\tFp::sqr({var(y)}, {var(src)});')
      else:
        print(f'\tFp::sqrLoop({var(y)}, {var(src)}, {n});')
    elif op[0] == 'mul':
      print(f'\tFp::mul({var(op[1])}, {var(op[2])}, {var(op[3])});')
    elif op[0] == 'set':
      print(f'\tt = {var(op[1])};')
    elif op[0] == 'setmul':
      print(f'\tFp::mul(t, {var(op[1])}, {var(op[2])});')
    elif op[0] == 'tmul':
      print(f'\tt *= {var(op[1])};')
    elif op[0] == 'last':
      n = op[1]
      if n == 0:
        print('\tx = t;')
      elif n == 1:
        print('\tFp::sqr(x, t);')
      else:
        print(f'\tFp::sqrLoop(x, t, {n});')
  print('}')

def makeStepOps(steps):
  lastUse = {}
  for idx, (i, n, j) in enumerate(steps):
    lastUse[i] = idx
    if j is not None:
      lastUse[j] = idx
  regOf, free, nRegs, ops = {0: 'a'}, [], 0, []
  for idx, (i, n, j) in enumerate(steps):
    ri, rj = regOf[i], None if j is None else regOf[j]
    if i != 0 and lastUse[i] == idx:
      free.append(ri)
    if j not in (None, 0, i) and n == 0 and lastUse[j] == idx:
      free.append(rj)
    if idx == len(steps) - 1:
      dst = 'x'
    elif ri in free and ri != rj:
      free.remove(ri); dst = ri
    elif n == 0 and rj in free:
      free.remove(rj); dst = rj
    else:
      cands = sorted([r for r in free if n == 0 or r != rj], key=lambda r: int(r[1:]))
      if cands:
        dst = cands[0]; free.remove(dst)
      else:
        dst = f't{nRegs}'; nRegs += 1
    if j not in (None, 0, i) and n > 0 and lastUse[j] == idx and rj not in free and rj != dst:
      free.append(rj)
    regOf[idx + 1] = dst
    ops.append((dst, ri, n, rj))
  return ops, nRegs

def evalStepOps(ops):
  S = M = 0
  regs = {'a': 1}
  for idx, (dst, ri, n, rj) in enumerate(ops):
    assert dst != 'a' and (dst == 'x') == (idx == len(ops) - 1)
    assert not (n > 0 and rj is not None and (dst == rj or (dst == 'x' and rj == 'a')))
    val = regs[ri] << n
    S += n
    if rj is not None:
      val += regs[rj]
      M += 1
    regs[dst] = val
  return regs['x'], S, M

def putStepFunc(name, p, ops, nRegs, S, M, note=None):
  suffix = f' ({note})' if note else ''
  print(f'/*\n\tx = a^((p-3)/4) for p = 0x{p:x}\n\t{S}S + {M}M = {S + M}{suffix}\n*/')
  print(f'template<class Fp>\nvoid pow{name}(Fp& x, const Fp& a)\n{{')
  print('\tFp ' + ', '.join(f't{i}' for i in range(nRegs)) + ';')
  cur = []
  for (dst, ri, n, rj) in ops:
    if rj is None:
      s = f'Fp::sqr({dst}, {ri});' if n == 1 else f'Fp::sqrLoop({dst}, {ri}, {n});'
    elif n == 0:
      s = f'{dst} *= {rj};' if dst == ri else (f'{dst} *= {ri};' if dst == rj else f'Fp::mul({dst}, {ri}, {rj});')
    elif dst == ri and n >= 2:
      s = f'sqrMul({dst}, {n}, {rj});'
    else:
      s = (f'Fp::sqr({dst}, {ri});' if n == 1 else f'Fp::sqrLoop({dst}, {ri}, {n});') + f' {dst} *= {rj};'
    if cur and (len(' '.join(cur)) + 1 + len(s) > 96 or len(cur) >= 4):
      print('\t' + ' '.join(cur))
      cur = []
    cur.append(s)
  if cur:
    print('\t' + ' '.join(cur))
  print('}')

def main():
  srcDir = os.path.dirname(os.path.abspath(__file__))
  print('#pragma once')
  print('/**')
  print('\t@file')
  print('\t@brief fixed addition chains of x^((p-3)/4)')
  print('\t@note generated by src/gen_recip_sqrt.py (do not edit)')
  print('*/')
  print('#include <stddef.h>')
  print()
  print('namespace mcl { namespace recip_sqrt {')
  print()
  print('// the id of the chains')
  print('enum {')
  print('\tchainNone = 0,')
  for (i, (curve, name)) in enumerate(chains):
    print(f'\tchain{name} = {i + 1},')
  print('\tchainNum')
  print('};')
  print()
  print('// t = t^(2^n) y for n >= 2')
  print('template<class Fp>')
  print('void sqrMul(Fp& t, size_t n, const Fp& y)')
  print('{')
  print('\tFp::sqrLoop(t, t, n);')
  print('\tt *= y;')
  print('}')
  for (prime, name) in chains:
    p = primeTbl[prime].v
    assert p % 4 == 3
    tbl, first, seq, steps, note = load(os.path.join(srcDir, 'addchain', prime + '.txt'))
    if steps:
      ops, nRegs = makeStepOps(steps)
      e, S, M = evalStepOps(ops)
      if e != (p - 3) // 4:
        raise Exception(f'bad chain {prime}')
      print()
      putStepFunc(name, p, ops, nRegs, S, M, note)
    else:
      ops = makeOps(tbl, first, seq)
      e, S, M = evalOps(ops)
      if e != (p - 3) // 4:
        raise Exception(f'bad chain {prime}')
      print()
      putFunc(name, p, ops, S, M)
    print(f'{prime}: {S}S + {M}M = {S + M}', file=sys.stderr)
  print()
  print('/*')
  print('\tx = a^((p-3)/4) by the chain id')
  print('\treturn false if id is chainNone (x is not set)')
  print('\tx may be the same as a')
  print('*/')
  print('template<class Fp>')
  print('bool powRecipSqrt(Fp& x, const Fp& a, int id)')
  print('{')
  print('\tswitch (id) {')
  for (curve, name) in chains:
    print(f'\tcase chain{name}: pow{name}(x, a); return true;')
  print('\tdefault: return false;')
  print('\t}')
  print('}')
  print()
  print('} } // mcl::recip_sqrt')

if __name__ == '__main__':
  main()
