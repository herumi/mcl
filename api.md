# C/C++ API

## Minimum sample

A sample demonstrating BLS12-381 usage:

### C
[sample/pairing_c.c](sample/pairing_c.c)

```bash
cd mcl
make -j4
make bin/pairing_c.exe && bin/pairing_c.exe
```

### C++
[sample/pairing.cpp](sample/pairing.cpp)

```bash
cd mcl
make -j4
make bin/pairing.exe && bin/pairing.exe
```

## Header and libraries

### C
To use BLS12-381, include `<mcl/bn_c384_256.h>` and link `libmcl.{a,so}`.

`384_256` indicates that the maximum bit size of `Fp` is 384, and the size of `Fr` is 256.

### C++
Include `<mcl/bls12_381.hpp>` and link `libmcl.{a,so}`.

## Notation

The elliptic curve equation is `E: y^2 = x^3 + b`.

- `Fp`: a finite field of prime order `p`, over which the curve is defined.
- `Fr`: a finite field of prime order `r`.
- `Fp2`: field extension over Fp of degree 2. Fp[i] / (i^2 + u).
- `Fp6`: field extension over Fp2 of degree 3. Fp2[v] / (v^3 - Xi) where Xi = i + xi_a.
- `Fp12`: field extension over Fp6 of degree 2. Fp6[w] / (w^2 - v).
- `G1`: the cyclic subgroup of E(Fp).
- `G2`: the cyclic subgroup of E'(Fp^2), where E' is a twist of E.
- `GT`: the cyclic subgroup of Fp12.
  - `G1`, `G2`, and `GT` have the order `r`.

The pairing e: G1 x G2 -> GT is the optimal ate pairing.

mcl treats `G1` and `G2` as additive groups and `GT` as a multiplicative group.

- `mclSize`: `unsigned int` if WebAssembly, otherwise `size_t`
- `mclInt`: `int` if WebAssembly, otherwise `int64_t`

### Curve Parameters
r = |G1| = |G2| = |GT|

curveType   | b|u|xi_a| r and p |
------------|-|-|-|------------------|
BN254       | 2|1|1|r = 0x2523648240000001ba344d8000000007ff9f800000000010a10000000000000d <br> p = 0x2523648240000001ba344d80000000086121000000000013a700000000000013 |
BN_SNARK1|3|1|9|r = 0x30644e72e131a029b85045b68181585d2833e84879b9709143e1f593f0000001 <br> p = 0x30644e72e131a029b85045b68181585d97816a916871ca8d3c208c16d87cfd47|
BLS12_381   | 4|1|1|r = 0x73eda753299d7d483339d80809a1d80553bda402fffe5bfeffffffff00000001 <br> p = 0x1a0111ea397fe69a4b1ba7b6434bacd764774b84f38512bf6730d2a0f6b0f6241eabfffeb153ffffb9feffffffffaaab |
BLS12_377|1|5|0|r = 0x12ab655e9a2ca55660b44d1e5c37b00159aa76fed00000010a11800000000001 <br> p = 0x1ae3a4617c510eac63b05c06ca1493b1a22d9f300f5138f1ef3622fba094800170b5d44300000008508c00000000001
BN381       | 2|1|1|r = 0x240026400f3d82b2e42de125b00158405b710818ac000007e0042f008e3e00000000001080046200000000000000000d <br> p = 0x240026400f3d82b2e42de125b00158405b710818ac00000840046200950400000000001380052e000000000000000013 |

## C Structures

### `mclBnFp`
This is a struct for `Fp`. The value is stored in Montgomery representation.

### `mclBnFr`
This is a struct for `Fr`. The value is stored in Montgomery representation.

### `mclBnFp2`
This is a struct for `Fp2` with a member `mclBnFp d[2]`.

An element `x` of `Fp2` is represented as `x = d[0] + d[1] i` where `i^2 = -1`.

### `mclBnG1`
This is a struct for `G1` with three members `x`, `y`, `z` of type `mclBnFp`.

An element `P` of `G1` is represented as `P = [x:y:z]` in Jacobian coordinates.

### `mclBnG2`
This is a struct for `G2` with three members `x`, `y`, `z` of type `mclBnFp2`.

An element `Q` of `G2` is represented as `Q = [x:y:z]` in Jacobian coordinates.

### `mclBnGT`

This is a struct for `GT` with a member `mclBnFp d[12]`.

## C++ Structures

The namespace is `mcl::bn`. `<mcl/bls12_381.hpp>` also provides the namespace `mcl::bls12`, which imports `mcl::bn`.

### `Fp`
This is a class for `Fp`.

### `Fr`
This is a class for `Fr`.

### `Fp2`
This is a struct for `Fp2` with members `a` and `b` of type `Fp`.

An element `x` of `Fp2` is represented as `x = a + b i` where `i^2 = -1`.

### `Fp6`
This is a struct for `Fp6` with members `a`, `b`, and `c` of type `Fp2`.

An element `x` of `Fp6` is represented as `x = a + b v + c v^2` where `v^3 = xi := 1 + i`.

### `Fp12`
This is a struct for `Fp12` with members `a` and `b` of type `Fp6`.

An element `x` of `Fp12` is represented as `x = a + b w` where `w^2 = v`.

### `G1`
This is a struct for `G1` with three members `x`, `y`, `z` of type `Fp`.

An element `P` of `G1` is represented as `P = [x:y:z]` in Jacobian coordinates.

### `G2`
This is a struct for `G2` with three members `x`, `y`, `z` of type `Fp2`.

An element `Q` of `G2` is represented as `Q = [x:y:z]` in Jacobian coordinates.

### `GT`

`GT` is an alias for `Fp12`.
However, it represents the set `{ x in Fp12 | x^r = 1}`.

### Parameter Settings and Supported Curves
By default, `MCL_FP_BIT=384` and `MCL_FR_BIT=256` are set.
If you want to change these values, use commands such as `make MCL_FP_BIT=256 MCL_FR_BIT=256`.
You must set the same macro and value to compile your application program.

MCL_FP_BIT|MCL_FR_BIT|sizeof Fr|sizeof Fp|supported curves
-|-|-|-|-
256|256|32|32|MCL_BN254, MCL_BN_SNARK1
384|256|48|32|+MCL_BLS12_381, MCL_BLS12_377
384|384|48|48|+MCL_BN382 (= MCL_BN381_1)

`MCL_BN382` is the BN curve with z = -(2^94 + 2^76 + 2^72 + 1); `p` and `r` are 382 bits. `MCL_BN381_1` is the old name of the same value.

`MCL_USE_GRUMPKIN` defines the class `GG` (the 2-cycle partner of a BN curve: the base field is `Fr` and the scalar field is `Fp`) and fixes the curve.

MCL_USE_GRUMPKIN|MCL_FP_BIT|MCL_FR_BIT|pairing curve|GG
-|-|-|-|-
1|256|256|BN\_SNARK1|Grumpkin (`MCL_GRUMPKIN`): y^2 = x^3 - 17, the generator is (1, sqrt(-16))
2|384|384|BN382|Grumpkin382 (`MCL_GRUMPKIN382`): y^2 = x^3 + 2, the generator is (-1, 1)

- `initGrumpkin()` initializes both the pairing and `GG` (it calls `initPairing` of the fixed curve). `getGGbasePoint()` returns the generator.
- `getG1basePoint()` returns the generator of G1 after `initPairing` / `initGrumpkin`: (1, 2) for BN\_SNARK1 and (-1, 1) for BN382 (it is zero after `initPairing` if `MCL_USE_GRUMPKIN=0`).
- `initGrumpkin` passes the `MCL_USE_GRUMPKIN` of the caller as the default argument `mode`. It fails without changing anything if `mode` is not equal to the `MCL_USE_GRUMPKIN` of the library, so don't specify `mode` explicitly.
- Only the `p` and the `r` of the fixed curve are accepted as the modulus of `Fp` / `Fr` (and the other `FpT`).
- The initialization of another curve or modulus fails (`*pb = false`, a nonzero return value or an exception) and does not change the current state: `initPairing(BN254)`, `initCurve<G1>(MCL_SECP256K1)`, `Fp::init(p)`, `mclBn_init(MCL_BN254, ...)`, ...
- The default argument of `initPairing` is still `BN254`, so `initPairing()` fails. Use `initGrumpkin()`.
- `GG` has only the group operations (add / mul / mulVec / foldVec / serialization).
- C API: `mclBn_init` of the fixed curve (`mclBn_init(MCL_BN_SNARK1, MCLBN_COMPILED_TIME_VAR)` or `MCL_BN382`) also initializes `GG`. The type is `mclBnGG` (`mclBnFr x, y, z`) and the scalar is `mclBnFp`. They are declared in `mcl/bn.h` only if `MCL_USE_GRUMPKIN` is defined as 1 or 2 before including it.

```
int mclBnGG_getBasePoint(mclBnGG *x);
mclSize mclBnGG_deserialize(mclBnGG *x, const void *buf, mclSize bufSize);
mclSize mclBnGG_serialize(void *buf, mclSize maxBufSize, const mclBnGG *x);
int mclBnGG_setStr(mclBnGG *x, const char *buf, mclSize bufSize, int ioMode);
mclSize mclBnGG_getStr(char *buf, mclSize maxBufSize, const mclBnGG *x, int ioMode);
void mclBnGG_clear(mclBnGG *x);
int mclBnGG_isValid(const mclBnGG *x);
int mclBnGG_isEqual(const mclBnGG *x, const mclBnGG *y);
int mclBnGG_isZero(const mclBnGG *x);
void mclBnGG_neg(mclBnGG *y, const mclBnGG *x);
void mclBnGG_dbl(mclBnGG *y, const mclBnGG *x);
void mclBnGG_normalize(mclBnGG *y, const mclBnGG *x);
void mclBnGG_add(mclBnGG *z, const mclBnGG *x, const mclBnGG *y);
void mclBnGG_sub(mclBnGG *z, const mclBnGG *x, const mclBnGG *y);
void mclBnGG_mul(mclBnGG *z, const mclBnGG *x, const mclBnFp *y);
void mclBnGG_mulCT(mclBnGG *z, const mclBnGG *x, const mclBnFp *y);
void mclBnGG_mulVec(mclBnGG *z, const mclBnGG *x, const mclBnFp *y, mclSize n);
void mclBnGG_mulVecMT(mclBnGG *z, const mclBnGG *x, const mclBnFp *y, mclSize n, mclSize cpuN);
int mclBnGG_mulVecIntMT(mclBnGG *z, const mclBnGG *x, const void *y, mclSize n, mclSize cpuN, int mode);
void mclBnGG_mulEach(mclBnGG *x, const mclBnFp *y, mclSize n);
void mclBnGG_normalizeVec(mclBnGG *y, const mclBnGG *x, mclSize n);
```

- The functions are the same as those of `mclBnG1` except for the types. The cofactor of `GG` is 1, so there is no `mclBnGG_isValidOrder` (`mclBnGG_isValid` is enough). There is no hash-to-curve. The byte size of serialized `GG` is `mclBn_getFrByteSize()`.
- The AVX-512 IFMA kernels of MSM (`mulVec`, `mulEach`) are available for `G1` and `GG` of both settings. BN382 without `MCL_USE_GRUMPKIN=2` (`MCL_FP_BIT=MCL_FR_BIT=384`) does not use the kernel.

## Thread safety
All functions except initialization and global setting changes are thread-safe.
`mcl::ec::setParallelFor` is a global setting: call it before `mulVec` / `millerLoopVec` run on other threads (typically once after `initPairing`).

## Initialization

### C

Initialize the mcl library. Call this function first before calling other functions.

```c
int mclBn_init(int curve, int compiledTimeVar);
```

- `curve`: specify the curve type
- `compiledTimeVar`: set `MCLBN_COMPILED_TIME_VAR`, a macro used to ensure that
the values are consistent between library build time and usage.
- return 0 on success.
- This is not thread safe.
- Do not call this function (or `initPairing`, `initGrumpkin`, `initCurve`, `Fp::init`, etc.) from the constructor of an object with static storage duration, i.e., before `main` starts. If mcl is linked statically, the static objects of the library may be initialized after those of the user and overwrite the parameters, and then the functions return wrong results or crash. Call it in `main` or later.

### C++

```cpp
void initPairing(bool *pb, const mcl::CurveParam& cp = mcl::BN254);
void initPairing(const mcl::CurveParam& cp = mcl::BN254); // throws an exception on error
```
Calling it before `main` starts is not supported (see above).

The curve parameters are defined in `mcl/curve_type.hpp`.
- mcl::BN254
- mcl::BN_SNARK1
- mcl::BLS12_381
- mcl::BLS12_377
- mcl::BN382 (= mcl::BN381_1)

## Global setting

```c
int mclBn_setMapToMode(int mode);
```
- `mode = MCL_MAP_TO_MODE_ORIGINAL`: the old hash-to-curve (for backward compatibility)
- `mode = MCL_MAP_TO_MODE_HASH_TO_CURVE`: the hash-to-curve defined in [RFC 9380 (Hashing to Elliptic Curves)](https://www.rfc-editor.org/rfc/rfc9380)

### Control to verify that a point of the elliptic curve has the order `r`.

This function affects `setStr()` and `deserialize()` for G1/G2.

### C
```c
void mclBn_verifyOrderG1(int doVerify);
void mclBn_verifyOrderG2(int doVerify);
```

### C++
```cpp
verifyOrderG1(bool doVerify);
verifyOrderG2(bool doVerify);
```

- verify if `doVerify` is 1, otherwise do not verify.
- The default values set by initialization are as follows: for BLS12 curves, both G1 and G2 are verified (a fast subgroup check is used). For BN curves, G1 is not verified (the cofactor is 1, so the check is unnecessary) and G2 is verified.
- Set `doVerify = 1` if protection against subgroup attacks is necessary.
- This is not thread-safe.

### Set DST for hash functions

### C
```c
int mclBnG1_setDst(const char *dst, mclSize dstSize);
int mclBnG2_setDst(const char *dst, mclSize dstSize);
```
return 0 if success else -1

### C++
```cpp
bool setDstG1(const char *dst, size_t dstSize);
bool setDstG2(const char *dst, size_t dstSize);
```
return true if success else false

- set `dst[0, dstSize)` to the DST for hash functions
- The default value:
  - G1: `BLS_SIG_BLS12381G1_XMD:SHA-256_SSWU_RO_POP_`
  - G2: `BLS_SIG_BLS12381G2_XMD:SHA-256_SSWU_RO_POP_`

## Setter / Getter

### Clear
Set `x` to zero.
```cpp
void mclBnFr_clear(mclBnFr *x);
void mclBnFp_clear(mclBnFp *x);
void mclBnFp2_clear(mclBnFp2 *x);
void mclBnG1_clear(mclBnG1 *x);
void mclBnG2_clear(mclBnG2 *x);
void mclBnGT_clear(mclBnGT *x);
```

C++
```c
T::clear();
```

### Set an integer `x` to `y`.
```c
void mclBnFp_setInt(mclBnFp *y, mclInt x);
void mclBnFr_setInt(mclBnFr *y, mclInt x);
void mclBnGT_setInt(mclBnGT *y, mclInt x);
```

C++
```cpp
T x = <integer literal>;
```

### Set `bufSize` bytes from `buf` to `x` with masking according to the following method.
```c
int mclBnFp_setLittleEndian(mclBnFp *x, const void *buf, mclSize bufSize);
int mclBnFr_setLittleEndian(mclBnFr *x, const void *buf, mclSize bufSize);
```

C++
```cpp
T::setArrayMask(const uint8_t *buf, size_t n);
```

1. set x = buf[0..bufSize-1] as little endian
2. x &= (1 << bitLen(r)) - 1
3. if (x >= r), then x &= (1 << (bitLen(r) - 1)) - 1

- always returns 0

### Set `bufSize` bytes from `buf` modulo `p` or `r` to `x`.
```c
int mclBnFp_setLittleEndianMod(mclBnFp *x, const void *buf, mclSize bufSize);
int mclBnFr_setLittleEndianMod(mclBnFr *x, const void *buf, mclSize bufSize);
int mclBnFp_setBigEndianMod(mclBnFp *x, const void *buf, mclSize bufSize);
int mclBnFr_setBigEndianMod(mclBnFr *x, const void *buf, mclSize bufSize);
```

C++
```cpp
void T::setLittleEndianMod(const uint8_t *buf, size_t bufSize);
void T::setBigEndianMod(const uint8_t *buf, size_t bufSize);
```

- return 0 if bufSize <= 64 (MCL_MAX_BUF_BYTE_SIZE), otherwise -1

### Get little-endian byte sequence in `buf` corresponding to `x`
```c
mclSize mclBnFr_getLittleEndian(void *buf, mclSize maxBufSize, const mclBnFr *x);
mclSize mclBnFp_getLittleEndian(void *buf, mclSize maxBufSize, const mclBnFp *x);
```

C++
```cpp
size_t T::getLittleEndian(uint8_t *buf, size_t maxBufSize) const
```

- write `x` to `buf` in little-endian format
- return the written size on success, otherwise 0
- NOTE: if `x` is zero, then `buf[0] = 0` and the function returns 1.

### Serialization
### Serialize
```c
mclSize mclBnFr_serialize(void *buf, mclSize maxBufSize, const mclBnFr *x);
mclSize mclBnG1_serialize(void *buf, mclSize maxBufSize, const mclBnG1 *x);
mclSize mclBnG2_serialize(void *buf, mclSize maxBufSize, const mclBnG2 *x);
mclSize mclBnGT_serialize(void *buf, mclSize maxBufSize, const mclBnGT *x);
mclSize mclBnFp_serialize(void *buf, mclSize maxBufSize, const mclBnFp *x);
mclSize mclBnFp2_serialize(void *buf, mclSize maxBufSize, const mclBnFp2 *x);
```

C++
```cpp
mclSize T::serialize(void *buf, mclSize maxBufSize) const;
```

- serialize `x` into `buf[0..maxBufSize-1]`
- return written byte size on success, otherwise 0

### Serialization Format
- `Fp` (resp. `Fr`): a little-endian byte sequence with a fixed size
  - the size is the return value of `mclBn_getFpByteSize()` (resp. `mclBn_getFrByteSize()`).
- `G1`: compressed with a fixed size
  - the size is equal to `mclBn_getG1ByteSize()` (=`mclBn_getFpByteSize()`).
- `G2`: compressed with a fixed size
  - the size is equal to `mclBn_getG2ByteSize()`.

A pseudo-code to serialize `P` of `G1` (resp. `G2`):
```python
size = mclBn_getG1ByteSize() # resp. mclBn_getG2ByteSize()
if P is zero:
  return [0] * size
else:
  P = P.normalize()
  s = P.x.serialize()
  # x in Fp2 is odd <=> x.a is odd
  if Fp is fullBit:
    s = [P.y is odd ? 3 : 2] + s # prepend one byte
  elif P.y is odd: # resp. P.y.d[0] is odd
    s[byte-length(s) - 1] |= 0x80
  return s
```

### Ethereum serialization mode for BLS12-381
```c
void mclBn_setETHserialization(int ETHserialization);
```
- Set `ETHserialization = 1` for Ethereum compatibility (default 0).
- See [FAQ](api.md#faq).

### Deserialize
```c
mclSize mclBnFr_deserialize(mclBnFr *x, const void *buf, mclSize bufSize);
mclSize mclBnG1_deserialize(mclBnG1 *x, const void *buf, mclSize bufSize);
mclSize mclBnG2_deserialize(mclBnG2 *x, const void *buf, mclSize bufSize);
mclSize mclBnGT_deserialize(mclBnGT *x, const void *buf, mclSize bufSize);
mclSize mclBnFp_deserialize(mclBnFp *x, const void *buf, mclSize bufSize);
mclSize mclBnFp2_deserialize(mclBnFp2 *x, const void *buf, mclSize bufSize);
```

C++
```cpp
mclSize T::deserialize(const void *buf, mclSize bufSize);
```

- deserialize `x` from `buf[0..bufSize-1]`
- return read size on success, otherwise 0
  - mclBnG1_deserialize and mclBnG2_deserialize check whether the point has the correct order of G1/G2.
  - mclBnGT_deserialize does not check it. Call mclBnGT_isValid if necessary.

## String conversion
### Get string
```c
mclSize mclBnFr_getStr(char *buf, mclSize maxBufSize, const mclBnFr *x, int ioMode);
mclSize mclBnG1_getStr(char *buf, mclSize maxBufSize, const mclBnG1 *x, int ioMode);
mclSize mclBnG2_getStr(char *buf, mclSize maxBufSize, const mclBnG2 *x, int ioMode);
mclSize mclBnGT_getStr(char *buf, mclSize maxBufSize, const mclBnGT *x, int ioMode);
mclSize mclBnFp_getStr(char *buf, mclSize maxBufSize, const mclBnFp *x, int ioMode);
```

C++
```cpp
size_t T::getStr(char *buf, size_t maxBufSize, int iMode = 0) const
```

- write `x` to `buf` according to `ioMode`
- `ioMode`
  - 2: binary number
  - 10: decimal number
  - 16: hexadecimal number
  - `MCLBN_IO_EC_PROJ`: output in Jacobian coordinates
- return `strlen(buf)` on success, otherwise 0.
- `buf` is terminated by `'\0'`. `maxBufSize` contains the terminator, so `strlen(buf) < maxBufSize` is necessary.
  - e.g., `maxBufSize` >= 65 is necessary for a hex string of 64 characters.

The meaning of the output of `G1`:
- `0`: infinity
- `1 <x> <y>`: affine coordinate
- `4 <x> <y> <z>`: Jacobian coordinates
- the element `<x>` of `G2` outputs `d[0] d[1]`.

### Set string
```c
int mclBnFr_setStr(mclBnFr *x, const char *buf, mclSize bufSize, int ioMode);
int mclBnG1_setStr(mclBnG1 *x, const char *buf, mclSize bufSize, int ioMode);
int mclBnG2_setStr(mclBnG2 *x, const char *buf, mclSize bufSize, int ioMode);
int mclBnGT_setStr(mclBnGT *x, const char *buf, mclSize bufSize, int ioMode);
int mclBnFp_setStr(mclBnFp *x, const char *buf, mclSize bufSize, int ioMode);
```

C++
```cpp
void T::setStr(bool *pb, const char *str, int iMode = 0)
void T::setStr(const char *str, int iMode = 0)
```

- set `buf[0..bufSize-1]` to `x` according to `ioMode`
  - mask and truncate the value if it is greater than (r or p).
  - See [masking](api.md#set-bufsize-bytes-from-buf-to-x-with-masking-according-to-the-following-method)
- A `bufSize` that is too large is rejected. The maximum length depends on compile options, but it is at least the bit length of the type of `x`.
- Setting a string for G1/G2 fails if the point is not on the elliptic curve.
  - By default, it also checks that the point has the correct order of G1/G2.
  - You can disable this check with `mclBn_verifyOrderG1(0)` / `mclBn_verifyOrderG2(0)`.
- return 0 if success else -1
  - *pb = result of setStr or throw exception if error (C++)
- `setStr` is lenient. Use `deserialize` if a strict check is necessary.
  - If `ioMode` is 0, then the base is determined by the prefix: `0x` (hexadecimal), `0b` (binary), otherwise decimal.
  - The prefix is also accepted if it matches `ioMode` (`0x` for 16, `0b` for 2). `setStr` fails if `0x` is used with `ioMode` = 2 or 10, or `0b` with `ioMode` = 10.
    - `0b...` with `ioMode` = 16 is read as a hexadecimal number.
  - A negative value `-x` is set as `r - x` (or `p - x`).
  - `mclBn*_setStr` returns 0 even if extra data follows the value after a space (e.g., `"123 456"` is read as 123). `T::setStr` of C++ fails for such a string.
  - mclBnG1_setStr and mclBnG2_setStr check whether the point has the correct order of G1/G2.
  - mclBnGT_setStr does not check it. Call mclBnGT_isValid if necessary.

If you want to use the same BLS12-381 generator as [zkcrypto](https://www.ietf.org/archive/id/draft-irtf-cfrg-pairing-friendly-curves-11.html#section-4.2.1) then,

```c
mclBnG1 P;
const char *g1Str = "1 0x17f1d3a73197d7942695638c4fa9ac0fc3688c4f9774b905a14e3a3f171bac586c55e83ff97a1aeffb3af00adb22c6bb 0x08b3f481e3aaa0f1a09e30ed741d8ae4fcf5e095d5d00af600db18cb2c04b3edd03cc744a2888ae40caa232946c5e7e1";
mclBnG1_setStr(&P, g1Str, strlen(g1Str), 16);

mclBnG2 Q;
const char *g2Str = "1 0x24aa2b2f08f0a91260805272dc51051c6e47ad4fa403b02b4510b647ae3d1770bac0326a805bbefd48056c8c121bdb8 0x13e02b6052719f607dacd3a088274f65596bd0d09920b61ab5da61bbdc7f5049334cf11213945d57e5ac7d055d042b7e 0x0ce5d527727d6e118cc9cdc6da2e351aadfd9baa8cbdd3a76d429a695160d12c923ac9cc3baca289e193548608b82801 0x0606c4a02ea734cc32acd2b02bc28b99cb3e287e85a763af267492ab572e99ab3f370d275cec1da1aaa9075ff05f79be";
mclBnG2_setStr(&Q, g2Str, strlen(g2Str), 16);
```


## Set a random value
Set `x` by a cryptographically secure pseudo-random number generator.
```c
int mclBnFr_setByCSPRNG(mclBnFr *x);
int mclBnFp_setByCSPRNG(mclBnFp *x);
```
C++
```cpp
void T::setByCSPRNG()
```
- `x` is (bitSize of the field + 128) random bits modulo the characteristic, so the statistical distance from the uniform distribution is less than 2^-128.
- The value made from the same random bytes differs from that of mcl before this change (it took the bits masked to bitSize, which was not uniform).

### Change random generator function
```c
void mclBn_setRandFunc(
  void *self,
  unsigned int (*readFunc)(void *self, void *buf, unsigned int bufSize)
);
```
- `self`: user-defined pointer
- `readFunc`: user-defined function, which writes random `bufSize` bytes to `buf` and returns `bufSize` if success else returns 0.
  - `readFunc` must be thread-safe.
- Set the default random function if `self == 0` and `readFunc == 0`.
- This is not thread-safe.

## Arithmetic operations
### neg / inv / sqr / add / sub / mul / div of `Fr`, `Fp`, `Fp2`, `GT`.
```c
void mclBnFr_neg(mclBnFr *y, const mclBnFr *x);
void mclBnFr_inv(mclBnFr *y, const mclBnFr *x);
// y[i] = 1/x[i] if x[i] != 0 else 0
// faster than normalizing each one individually
void mclBnFr_invVec(mclBnFr *y, const mclBnFr *x, mclSize n);
void mclBnFr_sqr(mclBnFr *y, const mclBnFr *x);
void mclBnFr_add(mclBnFr *z, const mclBnFr *x, const mclBnFr *y);
void mclBnFr_sub(mclBnFr *z, const mclBnFr *x, const mclBnFr *y);
void mclBnFr_mul(mclBnFr *z, const mclBnFr *x, const mclBnFr *y);
void mclBnFr_div(mclBnFr *z, const mclBnFr *x, const mclBnFr *y);
// z = x * y for a small integer y (faster than mclBnFr_mul with the converted y)
void mclBnFr_mulUnit(mclBnFr *z, const mclBnFr *x, uint32_t y);

void mclBnFp_neg(mclBnFp *y, const mclBnFp *x);
void mclBnFp_inv(mclBnFp *y, const mclBnFp *x);
void mclBnFp_invVec(mclBnFp *y, const mclBnFp *x, mclSize n);
void mclBnFp_sqr(mclBnFp *y, const mclBnFp *x);
void mclBnFp_add(mclBnFp *z, const mclBnFp *x, const mclBnFp *y);
void mclBnFp_sub(mclBnFp *z, const mclBnFp *x, const mclBnFp *y);
void mclBnFp_mul(mclBnFp *z, const mclBnFp *x, const mclBnFp *y);
void mclBnFp_div(mclBnFp *z, const mclBnFp *x, const mclBnFp *y);
void mclBnFp_mulUnit(mclBnFp *z, const mclBnFp *x, uint32_t y);

void mclBnFp2_neg(mclBnFp2 *y, const mclBnFp2 *x);
void mclBnFp2_inv(mclBnFp2 *y, const mclBnFp2 *x);
void mclBnFp2_sqr(mclBnFp2 *y, const mclBnFp2 *x);
void mclBnFp2_add(mclBnFp2 *z, const mclBnFp2 *x, const mclBnFp2 *y);
void mclBnFp2_sub(mclBnFp2 *z, const mclBnFp2 *x, const mclBnFp2 *y);
void mclBnFp2_mul(mclBnFp2 *z, const mclBnFp2 *x, const mclBnFp2 *y);
void mclBnFp2_div(mclBnFp2 *z, const mclBnFp2 *x, const mclBnFp2 *y);

void mclBnGT_inv(mclBnGT *y, const mclBnGT *x); // y = a - bw for x = a + bw where Fp12 = Fp6[w]
void mclBnGT_sqr(mclBnGT *y, const mclBnGT *x);
void mclBnGT_mul(mclBnGT *z, const mclBnGT *x, const mclBnGT *y);
void mclBnGT_div(mclBnGT *z, const mclBnGT *x, const mclBnGT *y);
```
- `x` of `inv` and `y` of `div` must not be zero.
- use `mclBnGT_invGeneric` for an element in Fp12 - GT.

- NOTE: The result of the following functions is not an element of GT because GT is a multiplicative group.

```c
void mclBnGT_neg(mclBnGT *y, const mclBnGT *x);
void mclBnGT_add(mclBnGT *z, const mclBnGT *x, const mclBnGT *y);
void mclBnGT_sub(mclBnGT *z, const mclBnGT *x, const mclBnGT *y);
```

C++
- `+`, `-`, `*`, `/`
```cpp
T::add(T& z, const T& x, const T& y);
T::sub(T& z, const T& x, const T& y);
T::mul(T& z, const T& x, const T& y);
T::div(T& z, const T& x, const T& y);
T::neg(T& y, const T& x);
T::inv(T& y, const T& x);
// y[i] = 1/x[i] if x[i] != 0 else 0
mcl::invVec(T y[], const T x[], size_t n);
```

### inner product of `Fr`, `Fp`
```c
void mclBnFr_innerProduct(mclBnFr *z, const mclBnFr *x, const mclBnFr *y, mclSize n);
void mclBnFp_innerProduct(mclBnFp *z, const mclBnFp *x, const mclBnFp *y, mclSize n);
```
C++
```cpp
T::innerProduct(T& z, const T *x, const T *y, size_t n);
```

- z = sum_{i=0}^{n-1} x[i] y[i]. z = 0 if n = 0. `z` may be an element of `x` or `y`.
- It is faster than a loop of `mul` and `add` because the products are added without the reduction and the sum is reduced only once.

### element-wise operation of the arrays of `Fr`, `Fp`
```c
#define MCL_VECOP_MUL_ADD 0 // z[i] += x[i] * y[0]
#define MCL_VECOP_LERP 1 // z[i] += (x[i] - z[i]) * y[0]
int mclBnFr_vecOp(mclBnFr *z, const mclBnFr *x, const mclBnFr *y, mclSize n, int mode);
int mclBnFp_vecOp(mclBnFp *z, const mclBnFp *x, const mclBnFp *y, mclSize n, int mode);
```
C++
```cpp
T::mulAddVec(T *z, const T *x, const T& y, size_t n);
T::lerpVec(T *z, const T *x, const T& y, size_t n);
```

- The C API selects the operation by `mode`, and the C++ API has a function for each operation.
- Return 0 if success else -1 (`mode` is not supported; `z` is not changed).
- `MCL_VECOP_MUL_ADD` (`mulAddVec`): z[i] += x[i] * y for i = 0, ..., n-1, where `y` is one element.
- `MCL_VECOP_LERP` (`lerpVec`): z[i] = z[i] + (x[i] - z[i]) * y for i = 0, ..., n-1, where `y` is one element (the linear interpolation: z[i] if y = 0, x[i] if y = 1). It binds a variable of a multilinear polynomial in the sum-check protocol: `lerpVec(z, z + h, r, h)` for a table `z` of size 2h.
- `y` may be an element of `z` or `x`. `z` and `x` may be the same array, but they must not overlap otherwise.
- It uses the AVX-512 IFMA / AVX-IFMA kernel if the modulus fits the limbs of the build: `Fr` on the `MCL_FR_BIT=256` build, `Fp` of BLS12-381 on the `MCL_FP_BIT=384` build, and `Fp` of BN254 on the `MCL_FP_BIT=256` build. The kernel is not used for a modulus of 256 bits or less on a 384-bit build (e.g., `Fp` of BN254 with `MCL_FP_BIT=384`) because it is slower than the loop.
- It is sequential. Split the range and add the results to run it in parallel.

### pow of `Fr`, `Fp`
- `pow(z, x, y)` means `z = x^y`.
- `powArray(z, x, y, ySize)` means z = x^y where y is a little endian `ySize`-byte sequence.

```c
// z = x^y
void mclBnFp_pow(mclBnFp *z, const mclBnFp *x, const mclBnFp *y);
void mclBnFr_pow(mclBnFr *z, const mclBnFr *x, const mclBnFr *y);

// return 0 if ySize <= mclBn_getFrByteSize() else -1
int mclBnFr_powArray(mclBnFr *z, const mclBnFr *x, const uint8_t *y, mclSize ySize);
// return 0 if ySize <= mclBn_getFpByteSize() else -1
int mclBnFp_powArray(mclBnFp *z, const mclBnFp *x, const uint8_t *y, mclSize ySize);
```

### Square root of `x`.
```c
int mclBnFr_squareRoot(mclBnFr *y, const mclBnFr *x);
int mclBnFp_squareRoot(mclBnFp *y, const mclBnFp *x);
int mclBnFp2_squareRoot(mclBnFp2 *y, const mclBnFp2 *x);
```
C++
```cpp
bool T::squareRoot(T& y, const T& x);
```

- `y` is one of the square roots of `x` if it exists.
- return 0 if success else -1

### add / sub / dbl / neg for `G1` and `G2`.
```c
void mclBnG1_neg(mclBnG1 *y, const mclBnG1 *x);
void mclBnG1_dbl(mclBnG1 *y, const mclBnG1 *x);
void mclBnG1_add(mclBnG1 *z, const mclBnG1 *x, const mclBnG1 *y);
void mclBnG1_sub(mclBnG1 *z, const mclBnG1 *x, const mclBnG1 *y);

void mclBnG2_neg(mclBnG2 *y, const mclBnG2 *x);
void mclBnG2_dbl(mclBnG2 *y, const mclBnG2 *x);
void mclBnG2_add(mclBnG2 *z, const mclBnG2 *x, const mclBnG2 *y);
void mclBnG2_sub(mclBnG2 *z, const mclBnG2 *x, const mclBnG2 *y);
```
C++
- `+`, `-`
  - T::add(T& z, const T& x, const T& y);
  - T::sub(T& z, const T& x, const T& y);
  - T::neg(T& y, const T& x);

### Convert a point from Jacobian/projective coordinates to affine.
```c
void mclBnG1_normalize(mclBnG1 *y, const mclBnG1 *x);
void mclBnG2_normalize(mclBnG2 *y, const mclBnG2 *x);

// y[i] = normalize(x[i]) for i = 0, 1, ..., n-1
// faster than normalizing each one individually
void mclBnG1_normalizeVec(mclBnG1 *y, const mclBnG1 *x, mclSize n);
void mclBnG2_normalizeVec(mclBnG2 *y, const mclBnG2 *x, mclSize n);
```

C++
```cpp
T::normalize(T& y, const T& x);
T::normalizeVec(T *y, const T *x, size_t n);
```

- convert `[x:y:z]` to `[x:y:1]` if `z != 0` else `[*:*:0]`

### scalar multiplication
```c
void mclBnG1_mul(mclBnG1 *z, const mclBnG1 *x, const mclBnFr *y);
void mclBnG2_mul(mclBnG2 *z, const mclBnG2 *x, const mclBnFr *y);
void mclBnGT_pow(mclBnGT *z, const mclBnGT *x, const mclBnFr *y);
```
C++
```cpp
T::mul(T& z, const T& x, const Fr& y);
```

- z = x * y for G1 / G2
- z = pow(x, y) for GT

- use `mclBnGT_powGeneric` for an element in Fp12 - GT.

### scalar multiplication by a fixed window method
```c
void mclBnG1_mulCT(mclBnG1 *z, const mclBnG1 *x, const mclBnFr *y);
void mclBnG2_mulCT(mclBnG2 *z, const mclBnG2 *x, const mclBnFr *y);
```
C++
```cpp
T::mulCT(T& z, const T& x, const Fr& y);
```

- z = x * y by a fixed window method, which adds an entry of the table for every window even if the digit of `y` is zero.
- NOTE: These functions are NOT strictly constant-time though they are named CT. Do not rely on them as a countermeasure against side-channel attacks.
  - The table is accessed by an index depending on `y`.
  - The number of the iterations depends on the bit length of the scalars split by GLV.
  - The addition of points has branches for the point at infinity.

### multi-scalar multiplication
```c
void mclBnG1_mulVec(mclBnG1 *z, const mclBnG1 *x, const mclBnFr *y, mclSize n);
void mclBnG2_mulVec(mclBnG2 *z, const mclBnG2 *x, const mclBnFr *y, mclSize n);
void mclBnGT_powVec(mclBnGT *z, const mclBnGT *x, const mclBnFr *y, mclSize n);
```
C++
```cpp
T::mulVec(T& z, const T* x, const Fr *y, size_t n);
```

- z = sum_{i=0}^{n-1} mul(x[i], y[i]) for G1 / G2.
- z = prod_{i=0}^{n-1} pow(x[i], y[i]) for GT.
- `x[]` is not modified. `T::mulVecConstRef` is an alias of `T::mulVec` (kept for compatibility).

`mulVecMT` runs in parallel by a parallel-for: it splits the windows and the point chunks into tasks. The library owns no thread if a parallel-for is registered by `setParallelFor`: otherwise the MT functions use `parallelForThread`, which uses a thread pool (see below).
```cpp
namespace mcl { namespace ec { // mcl/op.hpp
typedef void (*ParallelForTask)(size_t begin, size_t end, size_t tid, void *arg);
typedef void (*ParallelForFunc)(ParallelForTask task, void *arg, size_t n);
void setParallelFor(ParallelForFunc f, size_t maxThreads);
ParallelForFunc getParallelFor(size_t *pMaxThreads = 0);
void parallelForThread(ParallelForTask task, void *arg, size_t n);
void parallelForThreadN(ParallelForTask task, void *arg, size_t n, size_t nt);
} }
```
The rule: `mulVec`, `millerLoopVec` and `powVec` are always sequential (they are the MT functions with `cpuN = 1`). The MT functions (`mulVecMT`, `millerLoopVecMT`, `powVecMT`) are sequential if `cpuN = 1`; otherwise they use the parallel-for registered by `setParallelFor` if any (`cpuN` is ignored), otherwise `parallelForThread` (the threads of the OS) with `cpuN` threads (the number of the processors if `cpuN = 0`). So the MT functions are parallel without any setting, and no function changes the registration.
- `f(task, arg, n)` calls `task(begin, end, tid, arg)` for a partition `[begin, end)` of `[0, n)` (`begin < end`) on at most `maxThreads` threads (`tid` < the number of the parts <= `maxThreads`) and returns after all the parts are done. The tasks do not call `f` (not reentrant). The tasks of `mulVec` are the windows and the point chunks (see `mulVecCore` in src/glv.hpp), those of `millerLoopVec` are chunks of at least 16 pairs.
- `setParallelFor(f, maxThreads)` registers `f` (`f = 0` or `maxThreads <= 1`: sequential, `maxThreads = 0` is treated as 1). It is a global setting and not thread-safe: call it before `mulVec` etc. run on other threads (typically once after `initPairing`).
- `f` is implemented by the caller (a thread pool, std::thread, ...) or is `parallelForThread`. `setParallelFor(0, 1)` removes the registration. Register one when you have your own thread pool (so that the library does not create threads of its own). The registered one is used only by the MT functions with `cpuN != 1`.
- `getParallelFor` returns the registered function (0 if none) and its `maxThreads`.
- `parallelForThread` is the `ParallelForFunc` of the library by the threads of the OS (pthread or the Windows threads): `nt = min(maxThreads, n)` threads with the `maxThreads` of `setParallelFor`, `nt - 1` threads and the caller as the last one (the caller works in place of a thread which can not be created). The threads come from the thread pool below; they are created at each call and joined if `MCL_THREAD_POOL=0` is defined (`MCL_THREAD_POOL`: 0 no pool, 1 own worker threads (default), 2 the thread pool of the OS (Windows only, the same as 1 on the other OSes); include/mcl/config.hpp). The threads take the `n` tasks one by one (`task(i, i + 1, tid, arg)`) from a shared counter (cybozu::AtomicAdd) instead of equal shares decided in advance, so a slow thread (an efficiency core of a hybrid CPU) takes fewer tasks and the others do not wait for it. If `nt <= 1`, `task(0, n, 0, arg)` runs on the caller. `parallelForThreadN` is the same with `nt` given. They are sequential if `MCL_DONT_USE_THREAD` is defined (always for wasm and `MCL_STANDALONE`).
- The thread pool of `parallelForThread` (Linux / macOS, pthread; `MCL_THREAD_POOL` is not 0): the worker threads are created at the first parallel call (more are added if a later call requires more, at most 1024), wait for the next call and are joined at `exit`. A call costs tens of microseconds instead of about 26 microseconds per created thread, so the parallel `mulVec` starts from 128 (split) scalars (`MCL_MSM_PAR_MIN_N` in src/glv.hpp). The pool runs one call at a time: a call during another one (from another thread, or from a task of the running call) runs all its tasks on the caller (`task(0, n, 0, arg)`) and creates no thread, because the cores are already used by the running call. So `mulVecMT` called from many threads of the application at the same time does not oversubscribe the cores.
  - `fork`: the workers do not exist in the child process, so the pool is cleared in the child (`pthread_atfork`) and created again by its first parallel call. `fork` waits for the end of a call of `parallelForThread` running on another thread. If `fork` is called while `mulVec` is running on another thread, the set of the kept work buffers of that `mulVec` stays busy in the child (it is neither reused nor freed there: `mulVec` of the child uses the other sets).
- The thread pool of `parallelForThread` on Windows: the pool has its own workers as on Linux / macOS (one condition variable per worker, one call at a time; a call during another one runs on the caller only) by default (`MCL_THREAD_POOL=1`). The workers are not joined (the OS terminates them at exit); the module (exe or DLL) which contains the pool is pinned at the first parallel call (`GetModuleHandleEx` with `GET_MODULE_HANDLE_EX_FLAG_PIN`), so a DLL remains loaded after `FreeLibrary` (which succeeds) until the process exits. The thresholds of the parallel `mulVec` are the same as those of Linux / macOS.
  - If `MCL_THREAD_POOL=2` is defined, a call submits its tasks to the default thread pool of the process (`CreateThreadpoolWork`, Windows Vista or later) and waits for them. The library owns no thread, so nothing remains when the DLL is unloaded and nothing is done at exit, and the calls from several threads run at the same time. An empty call costs about 1 microsecond (tens of microseconds for the own workers), but the pool of the OS starts its callbacks one after another, so a call of many threads is slower than the own workers (`mulVec` of 2^6 to 2^11 points by about 5% and a caller with many small parallel calls by up to about 10% for 14-20 threads on i9-13900H).
- `mcl::ec::ParallelFor` (the pair of `f` and `maxThreads`) and `getParallelForOrThread(cpuN)` are how the library passes the chosen parallel-for to the MSM backends: they are not needed by the caller.
### multi-scalar multiplication of 64-bit integers
```c
#define MCL_MULVEC_U64 0 // y is const uint64_t*
#define MCL_MULVEC_I64 1 // y is const int64_t*
int mclBnG1_mulVecIntMT(mclBnG1 *z, const mclBnG1 *x, const void *y, mclSize n, mclSize cpuN, int mode);
int mclBnG2_mulVecIntMT(mclBnG2 *z, const mclBnG2 *x, const void *y, mclSize n, mclSize cpuN, int mode);
```
C++
```cpp
T::mulVecInt(T& z, const T* x, const int64_t *y, size_t n);
T::mulVecInt(T& z, const T* x, const uint64_t *y, size_t n);
T::mulVecIntMT(T& z, const T* x, const int64_t *y, size_t n, size_t cpuN = 0);
T::mulVecIntMT(T& z, const T* x, const uint64_t *y, size_t n, size_t cpuN = 0);
```

- z = sum_{i=0}^{n-1} mul(x[i], y[i]) for G1 / G2 / GG where y[i] is a 64-bit integer (`mclBnGG_mulVecIntMT` for GG).
- The C API selects the type of `y` by `mode` (`MCL_MULVEC_U64` or `MCL_MULVEC_I64`) and returns 0 if success else -1 (`mode` is not supported; `z` is not changed).
- Use it if the scalars are small integers.
- A negative value of `int64_t` costs the same as its absolute value (the sign is put on the digits of the bucket method).
- `mulVecInt` is sequential. The rule of `cpuN` is the same as `mulVecMT` (1: sequential).

### multi-threaded multi-scalar multiplication
```c
void mclBnG1_mulVecMT(mclBnG1 *z, const mclBnG1 *x, const mclBnFr *y, mclSize n, mclSize cpuN);
void mclBnG2_mulVecMT(mclBnG2 *z, const mclBnG2 *x, const mclBnFr *y, mclSize n, mclSize cpuN);
```
C++
```cpp
T::mulVecMT(T& z, const T* x, const Fr *y, size_t n, size_t cpuN = 0);
```

- `mulVec` with `cpuN` threads of the library (the number of the processors if `cpuN = 0`). If a parallel-for is registered by `mcl::ec::setParallelFor` and `cpuN != 1`, it is used and `cpuN` is ignored. `cpuN = 1` is always sequential: `mulVec` is `mulVecMT` with `cpuN = 1`. The registration is not changed.
- sequential if `MCL_DONT_USE_THREAD` (wasm, `MCL_STANDALONE`) and none is registered.

### the work buffers of mulVec
```c
void mclBn_freeMulVecBuffer(void);
```
C++
```cpp
void mcl::ec::freeMulVecBuffer();
```

- `mulVec` keeps its work buffers (the split scalars, the converted points and the bucket tables of the threads) after the call and reuses them in the next call, because the page faults of the first touch of a fresh `malloc` are a bottleneck of the parallel `mulVec` (glibc unmaps a large buffer by `free`, the heap of Windows returns the pages of a large block by `free`). The kept size is about the peak work size of the largest `mulVec` so far (a few tens of MB for 2^17 points).
- `mulVec` may be called concurrently from up to 8 threads with the kept buffers (the 9th call uses temporary buffers freed at its end). If `mulVec` is called from one thread at a time, only one set of the buffers is kept.
- `freeMulVecBuffer` frees the kept buffers (except those of a `mulVec` running on another thread). They are allocated again by the next `mulVec`.

### scalar multiplication of each point
```c
void mclBnG1_mulEach(mclBnG1 *x, const mclBnFr *y, mclSize n);
```
C++
```cpp
G1::mulEach(G1 *xVec, const Fr *yVec, size_t n);
```

- xVec[i] *= yVec[i]
- `G1::mulVec` and `G1::mulEach` for BLS12-381 use AVX-512 IFMA if possible
- `G2::mulVec` uses the AVX-512 IFMA kernel if `G1::mulVec` uses it, except for the curves whose G2 is not supported by the kernel (a != 0 or i^2 != -1 such as BLS12-377)
- AVX-IFMA (256-bit, without AVX-512 IFMA) on the `MCL_FP_BIT=384` build: `G1::mulVec`, `G2::mulVec`, `G1::mulEach`, `Fp::innerProduct`, `Fp::mulAddVec` and `Fp::lerpVec` of the curves whose p is 256 bits or less (BN254, ...) do not use the kernel, because it is slower than the generic one

## hash-to-curve function
### Set hash of `buf[0..bufSize-1]` to `x`
```c
int mclBnFr_setHashOf(mclBnFr *x, const void *buf, mclSize bufSize);
int mclBnFp_setHashOf(mclBnFp *x, const void *buf, mclSize bufSize);
```
C++
```cpp
T::setHashOf(const void *msg, size_t msgSize);
```

- always returns 0
- uses SHA-256 if the bit size of the field is not greater than 256, otherwise SHA-512
- sets the value in the same way as `setLittleEndian`.
- This function is for backward compatibility only. DON'T use it. Instead, apply `setLittleEndianMod` to the hashed value.

### map `x` to G1 / G2.
```c
int mclBnFp_mapToG1(mclBnG1 *y, const mclBnFp *x);
int mclBnFp2_mapToG2(mclBnG2 *y, const mclBnFp2 *x);
```

C++
```cpp
void mapToG1(G1& P, const Fp& x);
void mapToG2(G2& P, const Fp2& x);
```

- See `struct MapTo` in `src/map_impl.hpp` for details of the algorithm.
- return 0 if success else -1

If you want to use the MapTo function defined in [RFC 9380 (Hashing to Elliptic Curves)](https://www.rfc-editor.org/rfc/rfc9380), then use `mclBn_setMapToMode`.

```c
mclBn_setMapToMode(MCL_MAP_TO_MODE_HASH_TO_CURVE);
```
And if you want to change DST (domain separation tag), then use `setDst` functions.

```c
int mclBnG1_setDst(const char *dst, mclSize dstSize);
int mclBnG2_setDst(const char *dst, mclSize dstSize);
```

### hash and map to G1 / G2.
```c
int mclBnG1_hashAndMapTo(mclBnG1 *x, const void *buf, mclSize bufSize);
int mclBnG2_hashAndMapTo(mclBnG2 *x, const void *buf, mclSize bufSize);
```

C++
```cpp
void hashAndMapToG1(G1& P, const void *buf, size_t bufSize);
void hashAndMapToG2(G2& P, const void *buf, size_t bufSize);
```
- Combines the `setHashOf` and `mapTo` functions

## Pairing operations
The pairing function `e(P, Q)` consists of two parts:
  - `MillerLoop(P, Q)`
  - `finalExp(x)`

`finalExp` satisfies the following properties:
  - `e(P, Q) = finalExp(MillerLoop(P, Q))`
  - `e(P1, Q1) e(P2, Q2) = finalExp(MillerLoop(P1, Q1) MillerLoop(P2, Q2))`

### pairing
```c
void mclBn_pairing(mclBnGT *z, const mclBnG1 *x, const mclBnG2 *y);
```
C++
```cpp
void pairing(GT& z, const G1& x, const G2& y);
```

### millerLoop
```c
void mclBn_millerLoop(mclBnGT *z, const mclBnG1 *x, const mclBnG2 *y);
```
C++
```cpp
void millerLoop(GT& z, const G1& x, const G2& y);
```
### finalExp
```c
void mclBn_finalExp(mclBnGT *y, const mclBnGT *x);
```
C++
```cpp
void finalExp(GT& y, const GT& x);
```

## Variants of MillerLoop
### multi pairing
```c
void mclBn_millerLoopVec(mclBnGT *z, const mclBnG1 *x, const mclBnG2 *y, mclSize n);
```
C++
```cpp
void millerLoopVec(GT& z, const G1 *x, const G2 *y, size_t n);
```
- This function is for multi-pairing
  - computes prod_{i=0}^{n-1} MillerLoop(x[i], y[i])
  - prod_{i=0}^{n-1} e(x[i], y[i]) = finalExp(prod_{i=0}^{n-1} MillerLoop(x[i], y[i]))

```c
void mclBn_millerLoopVecMT(mclBnGT *z, const mclBnG1 *x, const mclBnG2 *y, mclSize n, mclSize cpuN);
```
- multi-threaded version of `mclBn_millerLoopVec` with `cpuN` threads: the points are split into chunks of at least 16 pairs and the chunks are the tasks of the parallel-for. The rule of `cpuN` is the same as `mulVecMT` (sequential if `cpuN = 1`, otherwise ignored if a parallel-for is registered by `mcl::ec::setParallelFor`, otherwise the threads of the library). `millerLoopVec` is `millerLoopVecMT` with `cpuN = 1` (always sequential).

### pairing for a fixed point of G2
```c
int mclBn_getUint64NumToPrecompute(void);
void mclBn_precomputeG2(uint64_t *Qbuf, const mclBnG2 *Q);
void mclBn_precomputedMillerLoop(mclBnGT *f, const mclBnG1 *P, const uint64_t *Qbuf);
```
These functions compute the same value as `pairing(P, Q)` as follows:
```c
uint64_t *Qbuf = (uint64_t*)malloc(mclBn_getUint64NumToPrecompute() * sizeof(uint64_t));
mclBn_precomputeG2(Qbuf, Q); // precomputing of Q
mclBn_precomputedMillerLoop(f, P, Qbuf); // pairing of any P of G1 and the fixed Q
free(Qbuf);
```

```c
void mclBn_precomputedMillerLoop2(
  mclBnGT *f,
  const mclBnG1 *P1, const uint64_t *Q1buf,
  const mclBnG1 *P2, const uint64_t *Q2buf
);
```
- compute `MillerLoop(P1, Q1buf) * MillerLoop(P2, Q2buf)`


```c
void mclBn_precomputedMillerLoop2mixed(
  mclBnGT *f,
  const mclBnG1 *P1, const mclBnG2 *Q1,
  const mclBnG1 *P2, const uint64_t *Q2buf
);
```
- compute `MillerLoop(P1, Q1) * MillerLoop(P2, Q2buf)`

## Check value
### Check validity
```c
int mclBnFr_isValid(const mclBnFr *x);
int mclBnFp_isValid(const mclBnFp *x);
int mclBnG1_isValid(const mclBnG1 *x);
int mclBnG2_isValid(const mclBnG2 *x);
```
C++
```cpp
bool T::isValid() const;
```
- return 1 if true else 0

### Check the order of a point
```c
int mclBnG1_isValidOrder(const mclBnG1 *x);
int mclBnG2_isValidOrder(const mclBnG2 *x);
```
C++
```cpp
bool T::isValidOrder() const;
```

- Check whether the order of `x` is valid or not
- return 1 if true else 0
- This function always performs the check regardless of the settings of `mclBn_verifyOrderG1` and `mclBn_verifyOrderG2`.

### Is equal / zero / one / isOdd
```c
int mclBnFr_isEqual(const mclBnFr *x, const mclBnFr *y);
int mclBnFr_isZero(const mclBnFr *x);
int mclBnFr_isOne(const mclBnFr *x);
int mclBnFr_isOdd(const mclBnFr *x);

int mclBnFp_isEqual(const mclBnFp *x, const mclBnFp *y);
int mclBnFp_isZero(const mclBnFp *x);
int mclBnFp_isOne(const mclBnFp *x);
int mclBnFp_isOdd(const mclBnFp *x);

int mclBnFp2_isEqual(const mclBnFp2 *x, const mclBnFp2 *y);
int mclBnFp2_isZero(const mclBnFp2 *x);
int mclBnFp2_isOne(const mclBnFp2 *x);

int mclBnG1_isEqual(const mclBnG1 *x, const mclBnG1 *y);
int mclBnG1_isZero(const mclBnG1 *x);

int mclBnG2_isEqual(const mclBnG2 *x, const mclBnG2 *y);
int mclBnG2_isZero(const mclBnG2 *x);

int mclBnGT_isEqual(const mclBnGT *x, const mclBnGT *y);
int mclBnGT_isZero(const mclBnGT *x);
int mclBnGT_isOne(const mclBnGT *x);
```
C++
```cpp
bool T::operator==(const T& rhs) const;
bool T::isZero() const;
bool T::isOne() const;
```

- return 1 (true) if true else 0 (false)

### isNegative
```c
int mclBnFr_isNegative(const mclBnFr *x);
int mclBnFp_isNegative(const mclBnFp *x);
```
return 1 if x >= half where half = (r + 1) / 2 (resp. (p + 1) / 2).

### Compare
```c
int mclBnFr_cmp(const mclBnFr *x, const mclBnFr *y);
int mclBnFp_cmp(const mclBnFp *x, const mclBnFp *y);
```
- compare `x` and `y` as unsigned integers
- return -1 if x < y, 0 if x == y, 1 if x > y
- NOTE: two Montgomery conversions may be required

## Lagrange interpolation

```c
int mclBn_FrLagrangeInterpolation(mclBnFr *out, const mclBnFr *xVec, const mclBnFr *yVec, mclSize k);
int mclBn_G1LagrangeInterpolation(mclBnG1 *out, const mclBnFr *xVec, const mclBnG1 *yVec, mclSize k);
int mclBn_G2LagrangeInterpolation(mclBnG2 *out, const mclBnFr *xVec, const mclBnG2 *yVec, mclSize k);
```
- Lagrange interpolation
- recover out = y(0) from {(xVec[i], yVec[i])} for {i=0..k-1}
- return 0 if success else -1
  - requires that xVec[i] != 0 and xVec[i] != xVec[j] for i != j

```c
int mclBn_FrEvaluatePolynomial(mclBnFr *out, const mclBnFr *cVec, mclSize cSize, const mclBnFr *x);
int mclBn_G1EvaluatePolynomial(mclBnG1 *out, const mclBnG1 *cVec, mclSize cSize, const mclBnFr *x);
int mclBn_G2EvaluatePolynomial(mclBnG2 *out, const mclBnG2 *cVec, mclSize cSize, const mclBnFr *x);
```
- Evaluate polynomial
- out = f(x) = c[0] + c[1] * x + ... + c[cSize - 1] * x^{cSize - 1}
- return 0 if success else -1
  - requires cSize >= 1

## FAQ
### Why is the value set by Fp::setStr different?
The value set by Fp::setStr is masked and truncated if it is greater than p (resp. r).
See [Set string](api.md#set-string)

### How do I set the hash value to Fr?
The behavior of the `setHashOf` function may be a little different from what you want.
  - [hash-to-curve function](#hash-to-curve-function)
  - [Set `bufSize` bytes from `buf` to `x` with masking](#set-bufsize-bytes-from-buf-to-x-with-masking-according-to-the-following-method)

Please use the following code:
```cpp
template<class F>
void setHash(F& x, const void *msg, size_t msgSize)
{
    uint8_t md[32];
    mcl::fp::sha256(md, sizeof(md), msg, msgSize);
    x.setBigEndianMod(md, sizeof(md));
    // or x.setLittleEndianMod(md, sizeof(md));
}
```

### What parameters of configuration are for Ethereum?
mcl supports various modes of the hash-to-curve function, serialize/deserialize, and getStr/setStr
for historical reasons and backward compatibility.

If using BLS12-381 and Ethereum compatibility mode, set
```cpp
// C++
Fp::setETHserialization(true);
Fr::setETHserialization(true);
bn::setMapToMode(MCL_MAP_TO_MODE_HASH_TO_CURVE);
```
or
```c
// C
mclBn_setETHserialization(1);
mclBn_setMapToMode(MCL_MAP_TO_MODE_HASH_TO_CURVE);
```
and use
```cpp
// C++
void Fp::setBigEndianMod(const uint8_t *x, size_t bufSize);
size_t T::serialize(void *buf, size_t maxBufSize) const
size_t T::deserialize(const void *buf, size_t bufSize);
```
or
```
// C
int mclBnFp_setBigEndianMod(mclBnFp *x, const void *buf, mclSize bufSize);
mclSize mclBnFp_serialize(void *buf, mclSize maxBufSize, const mclBnFp *x);
mclSize mclBnFp_deserialize(mclBnFp *x, const void *buf, mclSize bufSize);
```

Serialization of Fp/Fr
- Fp
  - 48 bytes data in big-endian format
- Fr
  - 32 bytes data in big-endian format
- G1
  - zero: `[0xc0: (47 bytes zero)]`
  - (x, y): `d = [48 bytes x]`, then `d[0] |= 0x80`, and `d[0] |= 0x20` if `y >= (p+1)/2`.
- G2
  - zero: `[0xc0: (95 bytes zero)]`
  - (x, y): `d = [96 bytes x]`, then `d[0] |= 0x80`, and `d[0] |= 0x20` if `b >= (p+1)/2` where `y = a + bi`.

See [Point Serialization Procedure](https://www.ietf.org/archive/id/draft-irtf-cfrg-pairing-friendly-curves-11.html#name-point-serialization-procedu) for details.
