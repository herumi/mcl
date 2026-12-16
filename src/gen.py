# Generate src/base{32,64}.ll (and base64m.ll for wasm) in LLVM-IR.
# Author : MITSUNARI Shigeo(@herumi)
# License : modified new BSD license http://opensource.org/licenses/BSD-3-Clause
import argparse
from s_xbyak_llvm import *
import common
import primetbl

unit = 0
unit2 = 0
bit = 0
N = 0

g_wasm = False

# function handles referenced across generators
g_mulUU = None
g_extractHigh = None
g_mulPos = None
g_makeNIST_P192 = None
g_mod_NIST_P192 = None
g_mulPv = {}  # bit -> Function
# (bit, isFullBit) -> Function of mcl_fp_add{NF}, mcl_fp_mont{NF}, mcl_fp_montRed{NF}
# (the callees of the generic functions of gen_generic)
g_fpAdd = {}
g_fpMont = {}
g_fpMontRed = {}
g_mclb_mul3 = None  # mclb_mul{N}
g_mclb_sqr3 = None  # mclb_sqr{N}

# return (x>>shift) % (2**size)
def extract(x, shift, size=0):
  if size == 0:
    size = unit
  t = lshr(x, shift)
  t = trunc(t, size)
  return t


def gen_makeNIST_P192():
  global g_makeNIST_P192
  resetGlobalIdx()
  p = Int(192)
  p0 = Int(64)
  p1 = Int(64)
  p2 = Int(64)
  _0 = Imm(0, 64)
  _1 = Imm(1, 64)
  _2 = Imm(2, 64)
  with Function('makeNIST_P192L', p, private=False) as f:
    p0 = sub(_0, _1)
    p1 = sub(_0, _2)
    p2 = sub(_0, _1)
    p0 = zext(p0, 192)
    p1 = zext(p1, 192)
    p2 = zext(p2, 192)
    p1 = shl(p1, 64)
    p2 = shl(p2, 128)
    p = add(p0, p1)
    p = add(p, p2)
    ret(p)
  g_makeNIST_P192 = f


def gen_mcl_fpDbl_mod_NIST_P192():
  global g_mod_NIST_P192
  resetGlobalIdx()
  out = IntPtr(unit)
  px = IntPtr(unit)
  dummy = IntPtr(unit)
  with Function('mcl_fpDbl_mod_NIST_P192L', Void, out, px, dummy, private=False) as f:
    n = 192 // unit
    L = loadN(px, n)
    L = zext(L, 256)
    H192 = loadN(px, n, n)
    H = zext(H192, 256)
    H10 = shl(H192, 64)
    H10 = zext(H10, 256)
    H2 = extract(H192, 128, 64)
    H2 = zext(H2, 256)
    H102 = or_(H10, H2)
    H2 = shl(H2, 64)
    t = add(L, H)
    t = add(t, H102)
    t = add(t, H2)
    e = lshr(t, 192)
    e = trunc(e, 64)
    e = zext(e, 256)
    e2 = shl(e, 64)
    e = or_(e, e2)
    t = trunc(t, 192)
    t = zext(t, 256)
    z = add(t, e)
    p = call(g_makeNIST_P192)
    p = zext(p, 256)
    zp = sub(z, p)
    c = trunc(lshr(zp, 192), 1)
    z = trunc(select(c, z, zp), 192)
    storeN(z, out)
    ret(Void)
  g_mod_NIST_P192 = f


def gen_mcl_fpDbl_mod_NIST_P521():
  resetGlobalIdx()
  length = 521
  n = length // unit
  rnd = unit * (n + 1)
  rem = length - n * unit
  mask = -(1 << rem)
  py = IntPtr(unit)
  px = IntPtr(unit)
  dummy = IntPtr(unit)
  with Function('mcl_fpDbl_mod_NIST_P521L', Void, py, px, dummy, private=False):
    x = loadN(px, n * 2 + 1)
    Lo = trunc(x, length)
    Lo = zext(Lo, rnd)
    H = lshr(x, length)
    H = trunc(H, rnd)
    t = add(Lo, H)
    t0 = lshr(t, length)
    t0 = and_(t0, Imm(1, rnd))
    t = add(t, t0)
    t = trunc(t, length)
    z0 = zext(t, rnd)
    t = extract(z0, n * unit)
    m = or_(t, Imm(mask, unit))
    for i in range(n):
      s = extract(z0, unit * i)
      m = and_(m, s)
    c = icmp(eq, m, Imm(-1, unit))
    zeroL = Label()
    nonzeroL = Label()
    br(c, zeroL, nonzeroL)
    L(zeroL)
    for i in range(n + 1):
      storeN(Imm(0, unit), py, i)
    ret(Void)
    L(nonzeroL)
    storeN(z0, py)
    ret(Void)


def gen_mcl_fp_sqr_NIST_P192():
  resetGlobalIdx()
  py = IntPtr(unit)
  px = IntPtr(unit)
  dummy = IntPtr(unit)
  with Function('mcl_fp_sqr_NIST_P192L', Void, py, px, dummy, private=False):
    buf = alloca_(unit, 192 * 2 // unit)
    call(g_mclb_sqr3, buf, px)
    call(g_mod_NIST_P192, py, buf, buf)
    ret(Void)


def gen_mcl_fp_mulNIST_P192():
  resetGlobalIdx()
  pz = IntPtr(unit)
  px = IntPtr(unit)
  py = IntPtr(unit)
  dummy = IntPtr(unit)
  with Function('mcl_fp_mulNIST_P192L', Void, pz, px, py, dummy, private=False):
    buf = alloca_(unit, 192 * 2 // unit)
    call(g_mclb_mul3, buf, px, py)
    call(g_mod_NIST_P192, pz, buf, buf)
    ret(Void)


# secp256k1: p = 2^256 - a, a = 2^32 + 977 = 0x1000003d1, so 2^256 = a (mod p).
# emit_mod_SECP256K1(x) : x (i512, x < p^2) -> x mod p (i256)
#   t = L + H a           (< 2^290; x = H 2^256 + L)
#   u = t0 + t1 a         (t = t1 2^256 + t0, t1 < 2^34, so u < 2^256 + 2^67)
#   v = u0 + u1 a         (u = u1 2^256 + u0, u1 in {0, 1}; if u1 = 1 then u0 < 2^67, so v < 2^256)
#   z = v < p ? v : v - p (v < 2^256 < 2p)
# The p argument of the functions is unused (the same signature as the generic ones).
# Generated at bit = 256 (after gen_mulPv) since mul/sqr use mulPv256x{unit}.
SECP256K1_A = 0x1000003d1
SECP256K1_P = (1 << 256) - SECP256K1_A

def emit_mod_SECP256K1(x):
  a = SECP256K1_A
  L = zext(trunc(x, 256), 320)
  H = zext(extract(x, 256, 256), 320)
  t = add(L, mul(H, a))
  t0 = trunc(t, 256)
  t1 = extract(t, 256, 64)
  t1a = mul(zext(t1, 128), a)
  u = add(zext(t0, 320), zext(t1a, 320))
  u0 = trunc(u, 256)
  u1 = extract(u, 256, 64)             # 0 or 1
  m = and_(sub(Imm(0, 64), u1), a)     # u1 ? a : 0
  v = add(u0, zext(m, 256))
  vp = sub(v, Imm(SECP256K1_P, 256))
  c = icmp(ult, v, Imm(SECP256K1_P, 256))
  return select(c, v, vp)


# xy = px[N] * py[N] as i{2*bit} (no reduction) with mulPv: the rows are
# accumulated in the (N+1)-unit accumulator t (as common.emit_mulPre) and the
# finished bottom units are collected into the i{2*bit} result.
def emit_mulPre_val(px, py):
  mulPv = g_mulPv[bit]
  y = load(py)
  t = call(mulPv, px, y)
  lo = zext(trunc(t, unit), bit * 2)
  t = lshr(t, unit)
  for i in range(1, N):
    y = load(getelementptr(py, i))
    t = add(t, call(mulPv, px, y))
    if i < N - 1:
      lo = or_(lo, shl(zext(trunc(t, unit), bit * 2), unit * i))
      t = lshr(t, unit)
  return or_(lo, shl(zext(t, bit * 2), unit * (N - 1)))


def gen_mcl_fpDbl_mod_SECP256K1():
  resetGlobalIdx()
  py = IntPtr(unit)
  px = IntPtr(unit)
  dummy = IntPtr(unit)
  with Function('mcl_fpDbl_mod_SECP256K1L', Void, py, px, dummy, private=False):
    x = loadN(px, N * 2)
    z = emit_mod_SECP256K1(x)
    storeN(z, py)
    ret(Void)


def gen_mcl_fp_sqr_SECP256K1():
  resetGlobalIdx()
  py = IntPtr(unit)
  px = IntPtr(unit)
  dummy = IntPtr(unit)
  with Function('mcl_fp_sqr_SECP256K1L', Void, py, px, dummy, private=False):
    x = [load(px)] + [load(getelementptr(px, i)) for i in range(1, N)]
    xx = common.sqrPre_raw(unit, x, N)
    z = emit_mod_SECP256K1(xx)
    storeN(z, py)
    ret(Void)


def gen_mcl_fp_mul_SECP256K1():
  resetGlobalIdx()
  pz = IntPtr(unit)
  px = IntPtr(unit)
  py = IntPtr(unit)
  dummy = IntPtr(unit)
  with Function('mcl_fp_mul_SECP256K1L', Void, pz, px, py, dummy, private=False):
    xy = emit_mulPre_val(px, py)
    z = emit_mod_SECP256K1(xy)
    storeN(z, pz)
    ret(Void)


def gen_SECP256K1():
  assert bit == 256
  gen_mcl_fpDbl_mod_SECP256K1()
  gen_mcl_fp_sqr_SECP256K1()
  gen_mcl_fp_mul_SECP256K1()


# declare mclb_mul{N}/mclb_sqr{N} (N = 192/unit) provided by bint{unit}.ll (or bint-x64 asm)
def declare_mclb_mul3():
  global g_mclb_mul3, g_mclb_sqr3
  N = 192 // unit
  p = IntPtr(unit)
  g_mclb_mul3 = Function(f'mclb_mul{N}', Void, p, p, p)
  declare(g_mclb_mul3)
  g_mclb_sqr3 = Function(f'mclb_sqr{N}', Void, p, p)
  declare(g_mclb_sqr3)


def gen_once():
  global g_mulUU, g_extractHigh, g_mulPos
  g_mulUU = common.gen_mulUU(unit, g_wasm)
  g_extractHigh = common.gen_extractHigh(unit)
  g_mulPos = common.gen_mulPos(unit, g_mulUU)
  declare_mclb_mul3()
  gen_makeNIST_P192()
  gen_mcl_fpDbl_mod_NIST_P192()
  gen_mcl_fp_sqr_NIST_P192()
  gen_mcl_fp_mulNIST_P192()
  gen_mcl_fpDbl_mod_NIST_P521()


def gen_mcl_fp_addsubPre(isAdd):
  if isAdd:
    name = f'mcl_fp_addPre{N}L'
  else:
    name = f'mcl_fp_subPre{N}L'
  common.gen_addsub(name, unit, N, isAdd)


def gen_mcl_fp_shr1():
  resetGlobalIdx()
  py = IntPtr(unit)
  px = IntPtr(unit)
  name = f'mcl_fp_shr1_{N}L'
  with Function(name, Void, py, px, private=False):
    x = loadN(px, N)
    x = lshr(x, 1)
    storeN(x, py)
    ret(Void)


def gen_mcl_fp_add(isFullBit=True):
  resetGlobalIdx()
  pz = IntPtr(unit)
  px = IntPtr(unit)
  py = IntPtr(unit)
  pp = IntPtr(unit)
  name = 'mcl_fp_add'
  if not isFullBit:
    name += 'NF'
  name += f'{N}L'
  with Function(name, Void, pz, px, py, pp, private=False) as f:
    # volatile (not for wasm): keep the operand loads unfused so that a
    # store-forwarded input (z = z + y) does not pay the folded-load latency;
    # 8.4 -> 6.2 clk for N = 6 on Xeon w9-3495X (the same as common.gen_fp_add)
    x = loadN(px, N, volatile=not g_wasm)
    y = loadN(py, N, volatile=not g_wasm)
    p = loadN(pp, N)
    z = common.emit_fp_add(unit, x, y, p, isFullBit)
    storeN(z, pz)
    ret(Void)
  g_fpAdd[(bit, isFullBit)] = f


def gen_mcl_fp_sub(isFullBit=True):
  resetGlobalIdx()
  pz = IntPtr(unit)
  px = IntPtr(unit)
  py = IntPtr(unit)
  pp = IntPtr(unit)
  name = 'mcl_fp_sub'
  if not isFullBit:
    name += 'NF'
  name += f'{N}L'
  with Function(name, Void, pz, px, py, pp, private=False):
    x = loadN(px, N)
    y = loadN(py, N)
    v, c = common.emit_fp_sub_raw(unit, x, y, isFullBit)
    p = loadN(pp, N)
    c = select(c, p, Imm(0, bit))
    v = add(v, c)
    storeN(v, pz)
    ret(Void)


def gen_mcl_fpDbl_add():
  resetGlobalIdx()
  pz = IntPtr(unit)
  px = IntPtr(unit)
  py = IntPtr(unit)
  pp = IntPtr(unit)
  name = f'mcl_fpDbl_add{N}L'
  with Function(name, Void, pz, px, py, pp, private=False):
    common.emit_fpDbl_add(unit, N, pz, px, py, pp)
    ret(Void)


def gen_mcl_fpDbl_sub():
  resetGlobalIdx()
  pz = IntPtr(unit)
  px = IntPtr(unit)
  py = IntPtr(unit)
  pp = IntPtr(unit)
  name = f'mcl_fpDbl_sub{N}L'
  with Function(name, Void, pz, px, py, pp, private=False):
    common.emit_fpDbl_sub(unit, N, pz, px, py, pp)
    ret(Void)


def gen_mulPv():
  name = f'mulPv{bit}x{unit}'
  g_mulPv[bit] = common.gen_mulPv(name, unit, N, g_mulPos, g_extractHigh)


def gen_mcl_fp_mont(isFullBit=True):
  resetGlobalIdx()
  pz = IntPtr(unit)
  px = IntPtr(unit)
  py = IntPtr(unit)
  pp = IntPtr(unit)
  name = 'mcl_fp_mont'
  if not isFullBit:
    name += 'NF'
  name += f'{N}L'
  # setAlias() in gen.cpp -> emit pointer args without 'noalias'
  with Function(name, Void, pz, px, py, pp, private=False, noalias=False) as f:
    rp = load(getelementptr(pp, -1))
    common.emit_mont(unit, N, pz, px, py, pp, rp, g_mulPv[bit], isFullBit)
    ret(Void)
  g_fpMont[(bit, isFullBit)] = f


def gen_mcl_fp_montRed(isFullBit=True):
  resetGlobalIdx()
  pz = IntPtr(unit)
  pxy = IntPtr(unit)
  pp = IntPtr(unit)
  name = 'mcl_fp_montRed'
  if not isFullBit:
    name += 'NF'
  name += f'{N}L'
  with Function(name, Void, pz, pxy, pp, private=False) as f:
    rp = load(getelementptr(pp, -1))
    p = loadN(pp, N)
    lo = loadN(pxy, N)
    z = common.emit_montRed(unit, N, lo, lambda i: load(getelementptr(pxy, N + i)), pp, p, rp, g_mulPv[bit], isFullBit)
    storeN(z, pz)
    ret(Void)
  g_fpMontRed[(bit, isFullBit)] = f


def gen_all():
  gen_mcl_fp_addsubPre(True)
  gen_mcl_fp_addsubPre(False)
  gen_mcl_fp_shr1()


def gen_addsub():
  gen_mcl_fp_add(True)
  gen_mcl_fp_add(False)
  gen_mcl_fp_sub(True)
  gen_mcl_fp_sub(False)
  gen_mcl_fpDbl_add()
  gen_mcl_fpDbl_sub()


def gen_mul():
  gen_mulPv()
  gen_mcl_fp_mont(True)
  gen_mcl_fp_mont(False)
  gen_mcl_fp_montRed(True)
  gen_mcl_fp_montRed(False)


def setBit(b):
  global bit, N
  bit = b
  N = b // unit


def setUnit(u):
  global unit, unit2
  unit = u
  unit2 = u * 2


# p-generic functions (p as the last argument, rp = p[-1]) of the A_ slots of
# Op for the LLVM configurations without x64 asm (fp.cpp setLLVMGenericCode;
# prototypes and the registration in llvm_proto.hpp by gen_llvm_proto.py)
# for bit = 256 and 384 (MCL_BINT_MAX_BIT): see common.gen_generic_fp (Fp:
# neg, mul2, sqr; add / sub / mont / montRed / fpDbl_add / fpDbl_sub are the
# functions above) and common.gen_generic_fp2 (Fp2 / Fp2Dbl). The Fp2
# functions are fixed to sizeof(Fp) = fpBit / unit units (MCL_FP_BIT_LLVM,
# the position of the second component) and to the (u, xi_a) of the pairing
# curves of primetbl.py. Not for wasm (the C++ Fp2 is faster there).
def gen_generic(fpBit):
  params = sorted({(cv.u, cv.xi_a) for cv in primetbl.curveTbl.values() if cv.u != 0})
  for b in (256, 384):
    setBit(b)
    addF = {fb: g_fpAdd[(b, fb)] for fb in (True, False)}
    montF = {fb: g_fpMont[(b, fb)] for fb in (True, False)}
    common.gen_generic_fp(unit, N, addF, montF, g_mulPv[b])
    if unit == 64: # the loop count is size_t
      common.gen_fp_sqrLoop(f'mcl_fp_sqrLoopNF{N}L', unit, N, g_mulPv[b])
    if b <= fpBit: # the Fp2 functions need sizeof(Fp) >= N units (e.g. MCL_FP_BIT=256 has no 384-bit Fp2)
      common.gen_generic_fp2(unit, N, fpBit // unit, params, g_fpMont[(b, False)], g_fpMontRed[(b, False)], g_mulPos, g_extractHigh)


# fpBit : MCL_FP_BIT (sizeof(Fp) of the Fp2 functions of gen_generic)
def gen(maxBitSize, fpBit):
  gen_once()
  bitTbl = [192, 224, 256, 384, 512]
  for b in bitTbl:
    if unit == 64 and b == 224:
      continue
    setBit(b)
    gen_mul()
    if b == 256:
      gen_SECP256K1()
    gen_all()
    gen_addsub()
  if unit == 64 and maxBitSize == 768:
    b = maxBitSize + unit * 2
    while b <= maxBitSize * 2:
      setBit(b)
      gen_all()
      b += unit * 2
  # mclb_modp{256,384}(Unit *dst, const Unit *src, size_t srcN, const Unit *para):
  # dst[N] = src[srcN] mod p for srcN <= 512/unit with the parameter block
  # para of struct mcl::Modp (see common.modp_param); one function per bit
  # size (the same name for unit = 32 and 64), used by Modp::init.
  for b in (256, 384):
    setBit(b)
    common.gen_modp(f'mclb_modp{b}', unit, N, 512 // unit, g_mulPv[b])
  if not g_wasm:
    gen_generic(fpBit)


def main():
  global g_wasm
  parser = argparse.ArgumentParser(description='generate base{32,64}.ll')
  parser.add_argument('-u', type=int, default=64, help='unit bit size (32 or 64)')
  parser.add_argument('-wasm', action='store_true', default=False, help='generate for wasm')
  parser.add_argument('-fpbit', type=int, default=384, help='MCL_FP_BIT (sizeof(Fp) of the Fp2 functions for the A_ slots)')
  opt = parser.parse_args()

  setUnit(opt.u)
  g_wasm = opt.wasm

  # MCL_FP_BIT default (see include/mcl/config.hpp). Only affects the
  # (currently unused) 768-bit add/sub extension.
  gen(384, opt.fpbit)
  term()


if __name__ == '__main__':
  main()
