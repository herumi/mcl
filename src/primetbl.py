# The table of the primes and the curves shared by mcl and mcl-ff:
#   mcl: src/gen_prime_tbl.py makes src/prime_tbl.hpp (the id of a prime is its position in primeTbl),
#        src/gen.py and src/gen_llvm_proto.py take the (u, xi_a) of the
#        pairing curves for the Fp2 functions of src/base{32,64}.ll
#   mcl-ff: src/gen_ff.py and src/gen_ff_x64.py take -type name-p / name-r
#        (getPrime; imported from $MCL_DIR/src)
# A prime is written only once in primeTbl and the curves refer to it by name.
from dataclasses import dataclass

@dataclass(frozen=True)
class Prime:
  name: str  # the key of primeTbl ('BLS12_381_P'); PRIME_<name> in src/prime_tbl.hpp
  v: int  # the value
  primeMode: str = 'PM_GENERIC'  # fp::PrimeMode of include/mcl/op.hpp

# The order is the id (1, 2, ...; 0 means unknown). Append a new prime to the end.
primeList = [
  Prime('BN254_P', 0x2523648240000001ba344d80000000086121000000000013a700000000000013),
  Prime('BN254_R', 0x2523648240000001ba344d8000000007ff9f800000000010a10000000000000d),
  Prime('BN_SNARK1_P', 0x30644e72e131a029b85045b68181585d97816a916871ca8d3c208c16d87cfd47),
  Prime('BN_SNARK1_R', 0x30644e72e131a029b85045b68181585d2833e84879b9709143e1f593f0000001),
  Prime('BLS12_381_P', 0x1a0111ea397fe69a4b1ba7b6434bacd764774b84f38512bf6730d2a0f6b0f6241eabfffeb153ffffb9feffffffffaaab),
  Prime('BLS12_381_R', 0x73eda753299d7d483339d80809a1d80553bda402fffe5bfeffffffff00000001),
  Prime('BLS12_377_P', 0x1ae3a4617c510eac63b05c06ca1493b1a22d9f300f5138f1ef3622fba094800170b5d44300000008508c00000000001),
  Prime('BLS12_377_R', 0x12ab655e9a2ca55660b44d1e5c37b00159aa76fed00000010a11800000000001),
  # p, r : 382 bits (MCL_BN382 = MCL_BN381_1), z = -(2^94 + 2^76 + 2^72 + 1)
  Prime('BN382_P', 0x240026400f3d82b2e42de125b00158405b710818ac00000840046200950400000000001380052e000000000000000013),
  Prime('BN382_R', 0x240026400f3d82b2e42de125b00158405b710818ac000007e0042f008e3e00000000001080046200000000000000000d),
  Prime('SECP256K1_P', 0xfffffffffffffffffffffffffffffffffffffffffffffffffffffffefffffc2f, 'PM_SECP256K1'),
  Prime('SECP256K1_R', 0xfffffffffffffffffffffffffffffffebaaedce6af48a03bbfd25e8cd0364141),
  Prime('NIST_P256_P', 0xffffffff00000001000000000000000000000000ffffffffffffffffffffffff),
  Prime('NIST_P256_R', 0xffffffff00000000ffffffffffffffffbce6faada7179e84f3b9cac2fc632551),
  Prime('NIST_P384_P', 0xfffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffeffffffff0000000000000000ffffffff),
  Prime('NIST_P384_R', 0xffffffffffffffffffffffffffffffffffffffffffffffffc7634d81f4372ddf581a0db248b0a77aecec196accc52973),
  # only for primeMode (the curves are deprecated)
  Prime('NIST_P192_P', 0xfffffffffffffffffffffffffffffffeffffffffffffffff, 'PM_NIST_P192'),
  Prime('NIST_P521_P', (1 << 521) - 1, 'PM_NIST_P521'),
]
primeTbl = {pr.name: pr for pr in primeList}
assert len(primeTbl) == len(primeList)
assert len({pr.v for pr in primeList}) == len(primeList)

# the id of the prime (>= 1)
def getPrimeId(name):
  return primeList.index(primeTbl[name]) + 1

@dataclass(frozen=True)
class Curve:
  name: str  # the key of curveTbl ('BLS12-381'); the -type of mcl-ff is name + '-p' / '-r'
  c: int  # the curve type of include/mcl/curve_type.h (the tag of mcl-ff is c{c}p / c{c}r)
  p: Prime  # characteristic
  r: Prime  # order
  u: int = 0  # Fp2 = Fp[i]/(i^2 + u) (0: no Fp2)
  xi_a: int = 0  # xi = xi_a + i (Fp6 / Fp12)
  b: int = 0  # y^2 = x^3 + b (0: unknown)

# p and r are the names of primeTbl
def makeCurve(name, c, p, r, **kwargs):
  return Curve(name, c, primeTbl[p], primeTbl[r], **kwargs)

curveTbl = {cv.name: cv for cv in [
  makeCurve('BN254', 0, 'BN254_P', 'BN254_R', u=1, xi_a=1, b=2),
  makeCurve('BN-SNARK', 4, 'BN_SNARK1_P', 'BN_SNARK1_R', u=1, xi_a=9, b=3),
  makeCurve('BLS12-381', 5, 'BLS12_381_P', 'BLS12_381_R', u=1, xi_a=1, b=4),
  makeCurve('BLS12-377', 8, 'BLS12_377_P', 'BLS12_377_R', u=5, xi_a=0, b=1),
  makeCurve('secp256k1', 102, 'SECP256K1_P', 'SECP256K1_R', b=7),
  # the 2-cycle with BN-SNARK : p = the r of BN-SNARK, r = the p of BN-SNARK (y^2 = x^3 - 17, class GG of mcl)
  makeCurve('Grumpkin', 110, 'BN_SNARK1_R', 'BN_SNARK1_P', b=-17),
  makeCurve('BN382', 1, 'BN382_P', 'BN382_R', u=1, xi_a=1, b=2),
  # the 2-cycle with BN382 : p = the r of BN382, r = the p of BN382 (y^2 = x^3 + 2, class GG of mcl if MCL_USE_GRUMPKIN=2)
  makeCurve('Grumpkin382', 111, 'BN382_R', 'BN382_P', b=2),
  # y^2 = x^3 - 3x + b
  makeCurve('NIST-P256', 107, 'NIST_P256_P', 'NIST_P256_R'),
  makeCurve('NIST-P384', 103, 'NIST_P384_P', 'NIST_P384_R'),
]}

# the primes only for the benchmark of mcl-ff : name -> (value, tag)
benchPrimeTbl = {
  'p511': (0x65b48e8f740f89bffc8ab0d15e3e4c4ab42d083aedc88c425afbfcc69322c9cda7aac6c567f35507516730cc1f0b4f25c2721bf457aca8351b81b90533c6c87b, 'c511p'),
}

# mcl-ff: -type 'BLS12-381-p' -> (p, 'c5p'), 'BN254-r' -> (r, 'c0r'), 'p511' -> (p, 'c511p')
def getPrime(typeName):
  if typeName in benchPrimeTbl:
    return benchPrimeTbl[typeName]
  if typeName in curveTbl:
    name, field = typeName, 'p'
  else:
    name, field = typeName.rsplit('-', 1)
  cv = curveTbl[name]
  assert field in ('p', 'r'), typeName
  x = cv.p.v if field == 'p' else cv.r.v
  return (x, f'c{cv.c}{field}')
