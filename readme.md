[![Build Status](https://github.com/herumi/mcl/actions/workflows/main.yml/badge.svg)](https://github.com/herumi/mcl/actions/workflows/main.yml)

# mcl

A portable and fast pairing-based cryptography library.

# Abstract

mcl is a library for pairing-based cryptography,
which supports the optimal Ate pairing over bn254 (a.k.a. alt_bn128; `BN_SNARK1` in mcl), BLS12-381, and other BN / BLS12 curves.
It also supports the group operations of the Grumpkin curves (the 2-cycle partners of BN curves).

[mzkp](https://github.com/herumi/mzkp) is a library of zero-knowledge proofs (Nova IVC, Spartan, Groth16) built on mcl.

# News
- 2027/01/01 v4.51
  - add C APIs for Grumpkin (mclBnGG_add etc.; define MCL_USE_GRUMPKIN before including mcl/bn.h)
  - add mulVecInt / mulVecIntMT for u64/i64 scalars, Fr/Fp::innerProduct, mulAddVec, lerpVec
  - improve the performance of mulVec a little
  - break backward compatibility
    - mulVec and mulVecMT(cpuN=1) are always sequential
    - thread pool: a parallel call during another one runs on the caller instead of creating threads
    - prefer clang-cl on Windows build (mk.bat, mklib.bat, cmake)
- 2026/12/23 v4.50 mulVec / mulVecMT take const pointers to the input points (C API: mclBnG1_mulVec etc.)
- 2026/12/22 v4.49
  - make setByCSPRNG uniform by reducing bitSize + 128 random bits mod p

# Performance

- Xeon: Intel Xeon w9-3495X (56 cores / 112 threads, AVX-512 IFMA), Linux, clang 21.1.8.
- M4: Apple M4 Pro (10 P-cores + 4 E-cores), macOS, Apple clang 21.0.0.
- Core Ultra: Intel Core Ultra 7 255H (6 P-cores + 8 E-cores + 2 LP E-cores, AVX-IFMA), Windows 11, Visual Studio 2026 (cl 19.51) + clang 22.1.3 (`mklib.bat`).
  - The CPU frequency is 4.6-4.9 GHz with 1 thread on a P-core and drops to 2.0-2.7 GHz with 16 threads, so the values of 16 threads (the median of 8 runs) vary from run to run.

"ratio" is (the time of the other library) / (the time of mcl v4.47), so mcl is faster if it is greater than 1.

mcl is built with the default `MCL_FP_BIT=384` and `MCL_FR_BIT=256` unless otherwise noted.

## Pairing

The comparison with [blst](https://github.com/supranational/blst) (2176dbe) on BLS12-381 and with [gnark-crypto](https://github.com/Consensys-Incorporated) (f708dfb8e, go 1.27.4) on bn254 (BN_SNARK1) on a single thread (usec).
The values of mcl built with `MCL_FP_BIT=256` are omitted because they are almost the same as those of `MCL_FP_BIT=384`.

Xeon

| curve | mcl | other | ratio |
|---|--:|--:|--:|
| BLS12-381 | 369.0 | 419.9 (blst) | 1.14 |
| bn254 | 241.5 | 276.0 (gnark) | 1.14 |

M4

| curve | mcl | other | ratio |
|---|--:|--:|--:|
| BLS12-381 | 253.2 | 291.8 (blst) | 1.15 |
| bn254 | 154.7 | 244.7 (gnark) | 1.58 |

Core Ultra (pinned to a P-core)

| curve | mcl | other | ratio |
|---|--:|--:|--:|
| BLS12-381 | 335.1 | 381.5 (gnark) | 1.14 |
| bn254 | 229.9 | 249.2 (gnark) | 1.08 |

## MSM (multi-scalar multiplication)

The comparison of `G1::mulVecMT` with `MultiExp` of gnark-crypto for n affine points of G1 and n random scalars of Fr (msec).
The values of bn254 are those of mcl built with `MCL_FP_BIT=256`. With the default `MCL_FP_BIT=384`, bn254 is 1.1-1.5x slower on Xeon and Core Ultra, and 1-6% slower on M4.

Xeon: 1 thread (56 threads)

| | n | mcl | gnark | ratio |
|---|---|--:|--:|--:|
| bn254 | 2^8 | 0.878 (0.168) | 2.130 (0.256) | 2.43 (1.52) |
| bn254 | 2^16 | 70.43 (3.386) | 204.5 (11.43) | 2.90 (3.38) |
| BLS12-381 | 2^8 | 1.554 (0.208) | 3.881 (0.398) | 2.50 (1.91) |
| BLS12-381 | 2^16 | 109.8 (5.187) | 335.7 (19.27) | 3.06 (3.71) |

M4: 1 thread (14 threads)

| | n | mcl | gnark | ratio |
|---|---|--:|--:|--:|
| bn254 | 2^8 | 0.907 (0.182) | 1.560 (0.255) | 1.72 (1.40) |
| bn254 | 2^16 | 91.99 (12.52) | 161.5 (19.05) | 1.76 (1.52) |
| BLS12-381 | 2^8 | 1.510 (0.271) | 2.521 (0.378) | 1.67 (1.39) |
| BLS12-381 | 2^16 | 157.0 (18.99) | 235.1 (27.69) | 1.50 (1.46) |

Core Ultra: 1 thread on a P-core (16 threads)

| | n | mcl | gnark | ratio |
|---|---|--:|--:|--:|
| bn254 | 2^8 | 1.120 (0.436) | 2.112 (0.604) | 1.89 (1.39) |
| bn254 | 2^16 | 100.5 (27.78) | 198.6 (45.35) | 1.98 (1.63) |
| BLS12-381 | 2^8 | 2.306 (0.755) | 3.660 (0.942) | 1.59 (1.25) |
| BLS12-381 | 2^16 | 211.1 (54.50) | 316.8 (74.66) | 1.50 (1.37) |

# Supported architectures

- x86-64 Windows + Visual Studio 2022 (or later)
- x86, x86-64 Linux + gcc/clang
- x86-64 / Apple Silicon macOS
- ARM / ARM64 Linux
- ARM64 Windows
- RISC-V (riscv64) Linux
- WebAssembly: see [mcl-wasm](https://github.com/herumi/mcl-wasm)
- Android: see [mcl-android](https://github.com/herumi/mcl-android)
- iOS
- s390x(systemz)
  - install llvm and clang, and `make UPDATE_ASM=1` once.
- Other platforms supported by LLVM may work.

# Supported curves

- BN curve: p(z) = 36z^4 + 36z^3 + 24z^2 + 6z + 1.
  - BN254: a BN curve over the 254-bit prime p(z) where z = -(2^62 + 2^55 + 1). This is not the curve called bn254 (alt_bn128) in other libraries.
  - BN\_SNARK1: the curve called bn254 or alt_bn128 in other libraries (Ethereum, gnark, ...); a BN curve over a 254-bit prime p such that n := p + 1 - t has high 2-adicity.
  - BN382 (= BN381\_1): a BN curve over the 382-bit prime p(z) where z = -(2^94 + 2^76 + 2^72 + 1).
  - BN462: a BN curve over the 462-bit prime p(z) where z = 2^114 + 2^101 - 2^14 - 1 (see the note below).
- BLS12\_381
- BLS12\_377
- BLS12\_461: a BLS12 curve over a 461-bit prime where z = -(2^77 - 2^50 - 2^33) (see the note below).
- Grumpkin: y^2 = x^3 - 17 over the Fr of BN\_SNARK1 (the 2-cycle with BN\_SNARK1, class `GG`, the group operations only, requires `MCL_USE_GRUMPKIN=1` and `MCL_FP_BIT=256`)
- Grumpkin382: y^2 = x^3 + 2 over the Fr of BN382 (the 2-cycle with BN382, class `GG`, the group operations only, requires `MCL_USE_GRUMPKIN=2` and `MCL_FP_BIT=MCL_FR_BIT=384`)

See [How to build with Grumpkin](#how-to-build-with-grumpkin) to use the Grumpkin curves.

Note: BN462 and BLS12\_461 require `MCL_FP_BIT` > 384, which is not available by default because `MCL_FP_BIT` and `MCL_FR_BIT` must be at most 384.
See [Compatibility](#version-v3-includes-breaking-changes-to-libdll-specifications) to enlarge the limit. These curves are not covered by the regular tests.

# BLS signature
See [bls](https://github.com/herumi/bls) if you want mcl for BLS-signature.

# C-API
See [api.md](api.md) and [FAQ](api.md#faq) for serialization and hash-to-curve.

# How to build on Linux and macOS
x86-64/ARM/ARM64 Linux, macOS and mingw64 are supported.

GMP is necessary only to build test programs.
- `sudo apt install libgmp-dev` on Ubuntu
- `brew install gmp` on macOS

`mulVecMT` and `millerLoopVecMT` use pthread on Linux / macOS (`-pthread` may be required to link statically with glibc < 2.34) and the Windows threads on Windows. No other library is required.

## How to build with Makefile

For x86-64 Linux and macOS,

```
git clone https://github.com/herumi/mcl
cd mcl
make -j4
```
clang++ is required except for x86-64 on Linux and Windows (MinGW).

```
make -j4 CXX=clang++
```

- `lib/libmcl.a`: static library
- `lib/libmcl.so`: shared library

## How to build with Grumpkin

The class `GG` (the Grumpkin curves) is not available in the default build. `MCL_USE_GRUMPKIN` enables it and fixes the pairing curve.

```
# BN_SNARK1 and Grumpkin
mkdir -p lib256 obj256 bin256
make -j4 bin256/grumpkin_test.exe MCL_FP_BIT=256 MCL_FR_BIT=256 MCL_USE_GRUMPKIN=1 LIB_DIR=lib256 OBJ_DIR=obj256 EXE_DIR=bin256
bin256/grumpkin_test.exe

# BN382 and Grumpkin382
mkdir -p lib384 obj384 bin384
make -j4 bin384/grumpkin_test.exe MCL_FP_BIT=384 MCL_FR_BIT=384 MCL_USE_GRUMPKIN=2 LIB_DIR=lib384 OBJ_DIR=obj384 EXE_DIR=bin384
bin384/grumpkin_test.exe
```
- `lib256/libmcl.a` and `lib384/libmcl.a` are the static libraries. Compile your program with the same `MCL_FP_BIT`, `MCL_FR_BIT`, and `MCL_USE_GRUMPKIN` as the library.
- Call `initGrumpkin()` instead of `initPairing()`. The initialization of another curve fails (see [api.md](api.md#parameter-settings-and-supported-curves)).
- See [How to build on 64-bit Windows with Visual Studio](#how-to-build-on-64-bit-windows-with-visual-studio) for `mklib.bat`.

## How to make from src/{base,bint}{32,64}.ll

clang (clang-cl on Windows) is necessary to build files with the suffix `.ll`.

- BIT = 64 (if 64-bit CPU) else 32
- `src/base${BIT}.ll` is necessary if `MCL_USE_LLVM` is defined.
  - This code is used if xbyak is not used.
- `src/bint${BIT}.ll` is necessary if `MCL_BINT_ASM=1`.
  - `src/asm/bint-x64-amd64.S` (`src/asm/bint-x64-mingw.S` on MinGW, `src/asm/bint-x64-win.asm` on Windows) is used instead if `MCL_BINT_ASM_X64=1`.
  - It is faster than `src/bint64.ll` because it uses mulx/adox/adcx if the CPU supports them (selected at runtime by `mcl::bint::getCpuType()`).

These files may be unified in the future.

## How to test the BLS12-381 pairing

```
# C
make bin/bn_c384_256_test.exe && bin/bn_c384_256_test.exe

# C++
make bin/bls12_test.exe && bin/bls12_test.exe
```

### How to make a library for BLS12-381 without Xbyak
On x64 environments, mcl uses JIT code, but if you want to avoid it,

```
make lib/libmcl.a MCL_STATIC_CODE=1 -j
# test of pairing
make test_static
```
The generated library supports only *BLS12_381* and requires compiler options `-DMCL_FP_BIT=384 -DMCL_STATIC_CODE`.

## How to profile on Linux

### Use perf
```
make MCL_USE_PROF=1 bin/bls12_test.exe
env MCL_PROF=1 bin/bls12_test.exe
```

### Use Intel VTune profiler
Suppose VTune is installed in `/opt/intel/vtune_amplifier/`.
```
make MCL_USE_PROF=2 bin/bls12_test.exe
env MCL_PROF=2 bin/bls12_test.exe
```

## How to build on 32-bit x86 Linux

Build GMP for 32-bit mode.

```
sudo apt install g++-multilib
sudo apt install clang-21
cd <GMP dir>
env ABI=32 ./configure --enable-cxx --prefix=<install dir>
make -j install
cd <mcl dir>
make ARCH=x86 LLVM_VER=-21 GMP_DIR=<install dir>
```

# How to build with CMake

For x86-64 Linux and macOS.
```
mkdir build
cd build
cmake ..
make
```

For other platforms (including MinGW), clang++ is required.
```
mkdir build
cd build
cmake .. -DCMAKE_CXX_COMPILER=clang++
make
```
Use `clang++` instead of gcc on mingw.

For Visual Studio,
```
mkdir build
cd build
cmake .. -A x64
msbuild mcl.sln /p:Configuration=Release /m
```
`clang++` (e.g. the Visual Studio C++ Clang tools) is used for `src/base64.ll` if it is found, as `mklib.bat` does.
Without it, the library is slower on CPUs without BMI2/ADX.
- `lib/Release/mcl.lib`: static library
- `bin/Release/{mcl.lib,mcl.dll}`: dynamic library
`cmake --install` puts them in `lib/` and `bin/` of the prefix in the same way.
They use the static CRT (`/MT`) as `mklib.bat` does; `-DMCL_MSVC_RUNTIME_DLL=ON` selects `/MD`.

## options

see `cmake .. -LA`.

## tests
Build test binaries in `./bin`.
```
cmake .. -DMCL_BUILD_TESTING=ON
make -j4
```

# How to build a library for arm with clang++ on Linux

```
make -f Makefile.cross BIT=32 TARGET=armv7l
sudo apt install g++-arm-linux-gnueabi
arm-linux-gnueabi-g++ sample/pairing.cpp -O3 -DNDEBUG -I ./include/ lib/libmcl.a -DMCL_FP_BIT=384
env QEMU_LD_PREFIX=/usr/arm-linux-gnueabi/ qemu-arm ./a.out
```

The static library `libbls384_256.a` built by `bls/Makefile.onelib` in [bls](https://github.com/herumi/bls) contains all mcl functions. So please see [the comment of Makefile.onelib](https://github.com/herumi/bls/blob/master/Makefile.onelib#L198) if you want to build this library on the other platform such as Mingw64 on Linux.

# How to build a library for RISC-V with clang++ on Linux
Install clang++ and

```
sudo apt install g++-14-riscv64-linux-gnu binutils-riscv64-unknown-elf
make -f Makefile.cross test TARGET=riscv64-linux-gnu LD_PREFIX=riscv64-linux-gnu
```

# How to build on 64-bit Windows with Visual Studio

The batch files are the primary way to build on Windows; CMake is also supported (see [How to build with CMake](#how-to-build-with-cmake)).

`mklib.bat` builds the library and `mk.bat` builds a test or sample with it.
```
mklib [dll] [clang=(0|1|2)] [-256] [-grumpkin] [-grumpkin382]
mk (-s|-d) <source file>
```
- `dll`: build `bin\mcl.dll` (and `bin\mcl.lib` for import) instead of the static library `lib\mcl.lib`.
- `clang=2` (default): build `src\base64.ll` with clang++ (`MCL_USE_LLVM=1`), and `src\fp.cpp` and `src\msm_avx.cpp` with clang-cl instead of cl, with the same optimization options as Makefile on x64 (`CLANG_CFLAGS` in `setvar.bat`). Some functions such as `Fr::mulUnit` become faster than cl.
  clang++ and clang-cl (installed by the LLVM component of Visual Studio) are required. If they are not found, a warning is shown and `clang=0` is used.
- `clang=1`: build `src\base64.ll` with clang++ and the others with cl.
- `clang=0`: build without clang++ (`src\base64.ll` is not used).
- `mklib` leaves `USE_CLANG` in the environment, and then `mk` uses the same compiler (clang-cl if `USE_CLANG` is 2 or not defined; it warns and uses cl if clang-cl is not found).
  A program that links the library built with `clang=2` requires `clang_rt.builtins-x86_64.lib` (`CLANG_RT_LIB` in `setvar.bat`, found via `clang -print-resource-dir`); `mk` adds it if clang is found.
- `-256`: build with `MCL_FP_BIT=256` (BN254, secp256k1, ...) into `obj256\` and `lib\mcl256.lib` (`bin\mcl256.dll` and `bin\mcl256.lib` with `dll`) instead of `obj\` and `lib\mcl.lib` (`MCL_FP_BIT=384`), so that both libraries can coexist.
- `-grumpkin`: also define `MCL_USE_GRUMPKIN=1` (the curve `GG`, Grumpkin). It requires `-256`.
  `mklib` leaves `MCL_FP_BIT` and `MCL_USE_GRUMPKIN` in the environment, and then `mk` compiles with the same flags and links `lib\mcl256.lib` (`bin\mcl256.lib`).
- `-grumpkin382`: define `MCL_USE_GRUMPKIN=2` (the curve `GG`, Grumpkin382) and `MCL_FR_BIT=384`, and build into `obj384\` and `lib\mcl384.lib`. It can not be used with `-256`.
- `mk -s` links `lib\mcl.lib` and `mk -d` links `bin\mcl.lib` with `/DMCL_DLL`. The executable is put in `bin\`.

Open a console window, and
```
git clone https://github.com/herumi/mcl
cd mcl

# static library (support both C/C++ API)
mklib
mk -s test\bls12_test.cpp && bin\bls12_test.exe

# dynamic library (support both C/C++ API)
mklib dll
mk -d test\bn_c384_256_test.cpp && bin\bn_c384_256_test.exe
mk -d test\bls12_test.cpp && bin\bls12_test.exe

# static library of MCL_FP_BIT=256 with Grumpkin (lib\mcl256.lib)
mklib -256 -grumpkin
mk -s test\grumpkin_test.cpp && bin\grumpkin_test.exe
```
A C++ client of `mcl.dll` must be compiled with `/DMCL_DLL` (`mk -d` does it); the static data of Fp, Fr, G1, and G2 then refers to the instances in the DLL.

# How to build ARM64 Windows binaries on x64 Windows
Install Clang for Visual Studio.

## Use batch files
Open command prompt and run
```
cd mcl
setvar_arm64.bat
"%VS_PATH%"\vc\auxiliary\build\vcvarsamd64_arm64.bat

# static library
mklib_arm64
mk_arm64 -s test\bls12_test.cpp

# dynamic library
mklib_arm64 dll
mk_arm64 -d test\bn_c384_256_test.cpp
```
- `lib/mcl.lib`: static library
- `bin/{mcl.lib,mcl.dll}`: dynamic library

## Use cmake

```
cd mcl
cmake -S . -B build -DCMAKE_TOOLCHAIN_FILE=cmake/arm64-windows-toolchain.cmake
cmake --build build --config Release
```
- `build/lib/mcl.lib`: static library
- `build/bin/{mcl.lib,mcl.dll}`: dynamic library

# How to build on ARM64 Windows

```
cd mcl
cmake -S . -B build -A arm64
cmake --build build --config Release
```
- The toolchain file is only needed for the x64-host cross build. On ARM64
Windows the build is detected automatically and uses the same code path.

# How to build for wasm(WebAssembly)
mcl supports emcc (Emscripten) and `test/bn_test.cpp` runs on browsers such as Firefox, Chrome and Edge.

* [IBE on browser](https://herumi.github.io/mcl-wasm/ibe-demo.html)
* [SHE on browser](https://herumi.github.io/she-wasm/she-demo.html)
* [BLS signature on browser](https://herumi.github.io/bls-wasm/bls-demo.html)

## Standalone wasm build with Makefile.wasm

Build `mcl.wasm` without Emscripten using clang's wasm target directly.

### Prerequisites

- clang/clang++, wasm-ld (LLVM 21 or later)
- wasm-opt (from [binaryen](https://github.com/WebAssembly/binaryen))
- python3

### Build

```bash
make -f Makefile.wasm LLVM_VER=-21
```

This generates `lib/mcl.wasm` and `lib/mcl_c.js` (wasm binary embedded as base64 in JS).

Set `LLVM_VER` to match your installed LLVM version suffix (e.g., `-21` for `clang-21`).

# Language bindings

## Node.js

* [mcl-wasm](https://www.npmjs.com/package/mcl-wasm) pairing library
* [bls-wasm](https://www.npmjs.com/package/bls-wasm) BLS signature library
* [she-wasm](https://www.npmjs.com/package/she-wasm) 2 Level Homomorphic Encryption library

## Java
See [java.md](https://github.com/herumi/mcl/blob/master/ffi/java/java.md)

## C#

```
cd mcl
mklib dll
cd ffi/cs
dotnet build mcl.sln
cd ../../bin
../ffi/cs/test/bin/Debug/net8.0/test.exe
```

# API for Two level homomorphic encryption
* [_Efficient Two-level Homomorphic Encryption in Prime-order Bilinear Groups and A Fast Implementation in WebAssembly_](https://dl.acm.org/citation.cfm?doid=3196494.3196552), N. Attrapadung, G. Hanaoka, S. Mitsunari, Y. Sakai,
K. Shimizu, and T. Teruya. ASIACCS 2018
* [she-api](https://github.com/herumi/mcl/blob/master/misc/she/she-api.md)
* [she-api(Japanese)](https://github.com/herumi/mcl/blob/master/misc/she/she-api-ja.md)

# References
* [ate-pairing](https://github.com/herumi/ate-pairing/)
* [_Faster Explicit Formulas for Computing Pairings over Ordinary Curves_](http://dx.doi.org/10.1007/978-3-642-20465-4_5),
 D.F. Aranha, K. Karabina, P. Longa, C.H. Gebotys, J. Lopez,
 EUROCRYPT 2011, ([preprint](http://eprint.iacr.org/2010/526))
* [_High-Speed Software Implementation of the Optimal Ate Pairing over Barreto-Naehrig Curves_](http://dx.doi.org/10.1007/978-3-642-17455-1_2),
   Jean-Luc Beuchat, Jorge Enrique González Díaz, Shigeo Mitsunari, Eiji Okamoto, Francisco Rodríguez-Henríquez, Tadanori Teruya,
  Pairing 2010, ([preprint](http://eprint.iacr.org/2010/354))
* [_Faster hashing to G2_](https://link.springer.com/chapter/10.1007/978-3-642-28496-0_25),Laura Fuentes-Castañeda,  Edward Knapp,  Francisco Rodríguez-Henríquez,
  SAC 2011, ([PDF](http://cacr.uwaterloo.ca/techreports/2011/cacr2011-26.pdf))
* [_Skew Frobenius Map and Efficient Scalar Multiplication for Pairing-Based Cryptography_](https://www.researchgate.net/publication/221282560_Skew_Frobenius_Map_and_Efficient_Scalar_Multiplication_for_Pairing-Based_Cryptography),
Y. Sakemi, Y. Nogami, K. Okeya, Y. Morikawa, CANS 2008.

# Compatibility

## Version v4 includes breaking changes.
- v4.30 re-adds support for Haswell or older CPUs, but this is likely to be removed again in roughly a year.
  - BMI2 (mulx) and ADX (adox, adcx) are used if the CPU supports them (Broadwell (2014) or later); `MCL_CPU=noadx` forces the portable code.
- v4.00 - v4.20 do not support Haswell or older CPUs.

## Version v3 includes breaking changes to lib/dll specifications.
- The default `mcl.{a,lib}` supports up to 384 bits for the field Fp over which the elliptic curve is defined,
and up to 256 bits for the order field Fr of the elliptic curve (`MCL_FP_BIT=384`, `MCL_FR_BIT=256`).
`MCL_FP_BIT` and `MCL_FR_BIT` must be at most 384 (`MCL_BINT_MAX_BIT` in `include/mcl/config.hpp`; the generated low-level functions support up to 384-bit multiplication),
so the initialization of a curve over a larger prime such as BN462 fails.
To enlarge the limit (up to 576 for the x64 assembly), set `MCL_BINT_MAX_BIT` in `include/mcl/config.hpp` and `BINT_MUL_N` (= `MCL_BINT_MAX_BIT` / 64) in `Makefile` to the same size,
and regenerate the low-level functions by `make update_all_asm` (requires LLVM) and `make header`.
- The arguments of the Fp/Fr initialization function have been changed.
- `mclbn***.{a,lib}` has been merged into mcl.{a,lib} and removed.

## Older versions

- mclBnGT_inv returns a - b w, a conjugate of x for x = a + b w in Fp12 = Fp6[w]
  - use mclBnGT_invGeneric if x is not in GT
- mclBn_setETHserialization(true) (de)serializes according to [ETH2.0 serialization of BLS12-381](https://www.ietf.org/archive/id/draft-irtf-cfrg-pairing-friendly-curves-11.html#name-point-serialization-procedu) when BLS12-381 is used.
- (Break backward compatibility) libmcl_dy.a is renamed to libmcl.a
  - The option SHARE_BASENAME_SUF is removed
- 2nd argument of `mclBn_init` is changed from `maxUnitSize` to `compiledTimeVar`, which must be `MCLBN_COMPILED_TIME_VAR`.
- break backward compatibility of mapToGi for BLS12. A map-to-function for BN is used.
(The old function, which used to be enabled by defining `MCL_USE_OLD_MAPTO_FOR_BLS12`, has been removed.)

# History
- 2026/12/17 v4.48
  - improve the performance of Fp::squareRoot for bn254 and BLS12-381 (thanks to verifyhash in [PR #246](https://github.com/herumi/mcl/pull/246))
  - improve the performance of Fp::pow for x64/M4 and Fp::sqr for M4
  - update the list of supported curves
- 2026/12/11 v4.47
  - improve the performance of Fp::mul on aarch64 and on Intel E-cores
  - improve the performance of mulVec (MSM) on Apple M4 by considering P/E cores
  - add AVX-IFMA kernel of G1::mulVec (e.g., for Arrow Lake)
  - add {AVX-,AVX-512} IFMA kernel of G2::mulVec
  - new multi-threaded NTT (`mcl/ntt.hpp`), which supports BN_SNARK1 and BLS12-381
    - The previous implementation is renamed to `mcl/ntt_old.hpp`
- 2026/12/04 v4.46 improve the performance of squareRoot, hashAndMapTo{G1, G2}, pairing on BN_SNARK1, multi-thread version of msm.
- 2026/11/30 v4.45
  - `MCL_USE_GRUMPKIN=1` fixes the curve to BN\_SNARK1 and Grumpkin. The initialization of another curve or modulus (e.g., `initPairing(BN254)`, `initCurve<G1>(MCL_SECP256K1)`, `Fp::init(p)`) fails and does not change the current state (see [api.md](api.md#parameter-settings-and-supported-curves)).
  - `MCL_USE_GRUMPKIN=2` (`MCL_FP_BIT=MCL_FR_BIT=384`) fixes the curve to BN382 (`MCL_BN382` = `MCL_BN381_1`) and Grumpkin382, the 2-cycle partner of BN382.
  - `initGrumpkin()` calls `initPairing` of the fixed curve, and fails if the `MCL_USE_GRUMPKIN` of the caller is not equal to that of the library.
  - fix getStr() writing one byte past the buffer
- 2026/11/18 v4.44
  - `mulVec` keeps its work buffers and reuses them in the next call to reduce page faults (effective mainly on Windows).
    - `mcl::ec::freeMulVecBuffer()` / `mclBn_freeMulVecBuffer()` frees them (see [api.md](api.md#the-work-buffers-of-mulvec)).
  - `parallelForThread` takes the tasks dynamically, so that a slow thread does not make the others wait.
  - Add `Fp::setArrayRaw`. `mklib.bat` supports `-256` and `-grumpkin`.
- 2026/11/11 v4.43
  - `mulVec` (MSM) runs in parallel by a parallel-for registered with `mcl::ec::setParallelFor` (see [api.md](api.md#multi-scalar-multiplication)).
  - `mulVecMT` and `millerLoopVecMT` use the threads of the OS by default; OpenMP is no longer used (`MCL_USE_OMP` is removed).
  - Add the Grumpkin curve (class `GG`). `initGrumpkin()` after `initPairing(BN_SNARK1)`; add / mul / mulVec (MSM) / serialization (no pairing, no hash-to-curve).
    - Available only with `MCL_USE_GRUMPKIN=1` (requires `MCL_FP_BIT=256`).
- 2026/11/06 v4.42 improve the performance of MSM ({G1,G2}::mulVec) since v4.30 about 1.5-2.3x (w/ AVX-512 IFMA), 1.3-1.7x (w/o AVX-512), and 1.2-1.8x (Apple M4).
- 2026/11/04 v4.40 improve the performance of hashAndMapTo{G1,G2} by using SHA-NI for SHA-256.
- 2026/10/18 v4.30 re-add support for Haswell or older CPUs
- 2026/10/02 v4.20 improve the performance of finalExp by about 12% and pairing by about 8%.
- 2026/09/16 v4.00 improve the performance of pairing on Apple M4 (aarch64) by about 14%. Haswell or older CPUs are not supported (see [Compatibility](#compatibility)).
- 2025/09/23 v3.04 fix memory leak of some operations on Windows
- 2025/07/14 v3.01 remove unintended G1::isValidOrder on BN curve. This improves the performance of deserialization of a point of G1.
- 2025/05/22 v3.00 breaking changes to lib/dll specifications (see [Compatibility](#compatibility))
- 2022/04/11 v1.61 fix mul(G, G, F) for F = Fp
- 2022/04/10 v1.60 improve {G1,G2}::mulVec
- 2022/03/25 v1.59 add set DST functions for hashMapToGi
- 2022/03/24 add F::invVec, G::normalizeVec
- 2022/03/08 v1.58 improve SECP256K1 for x64
- 2022/02/13 v1.57 add mulVecMT
- 2021/08/26 v1.52 improve {G1,G2}::isValidOrder() for BLS12-381
- 2021/05/04 v1.50 support s390x(systemz)
- 2021/04/21 v1.41 fix inner function of mapToGi for large dst (not affect hashAndMapToGi)
- 2021/05/24 v1.40 fix sigsegv in valgrind
- 2021/01/28 v1.31 fix: call setOrder in init for isValidOrder
- 2021/01/28 v1.30 a little optimization of Fp operations
- 2020/11/14 v1.28 support M1 mac
- 2020/06/07 v1.22 remove old hash-to-curve functions
- 2020/06/04 v1.21 mapToG1 and hashAndMapToG1 are compatible to irtf/eip-2537
- 2020/05/13 v1.09 support draft-irtf-cfrg-hash-to-curve-07
- 2020/03/26 v1.07 change DST for hash-to-curve-06
- 2020/03/15 v1.06 support hash-to-curve-06
- 2020/01/31 v1.05 mclBn_ethMsgToFp2 has changed to append zero byte at the end of msg
- 2020/01/25 v1.04 add new hash functions
- 2019/12/05 v1.03 disable to check the order in setStr
- 2019/09/30 v1.00 add some functions to bn.h; [api.md](api.md).
- 2019/09/22 v0.99 add mclBnG1_mulVec, etc.
- 2019/09/08 v0.98 bugfix Ec::add(P, Q, R) when P == R
- 2019/08/14 v0.97 add some C api functions
- 2019/07/26 v0.96 improved scalar multiplication
- 2019/06/03 v0.95 fix a parser of 0b10 with base = 16
- 2019/04/29 v0.94 mclBn_setETHserialization supports [ETH2.0 serialization of BLS12-381](https://www.ietf.org/archive/id/draft-irtf-cfrg-pairing-friendly-curves-11.html#name-point-serialization-procedu)
- 2019/04/24 v0.93 support ios
- 2019/03/22 v0.92 shortcut for Ec::mul(Px, P, x) if P = 0
- 2019/03/21 python binding of she256 for Linux/Mac/Windows
- 2019/03/14 v0.91 modp supports mcl-wasm
- 2019/03/12 v0.90 fix Vint::setArray(x) for x == this
- 2019/03/07 add mclBnFr_setLittleEndianMod, mclBnFp_setLittleEndianMod
- 2019/02/20 LagrangeInterpolation sets out = yVec[0] if k = 1
- 2019/01/31 add mclBnFp_mapToG1, mclBnFp2_mapToG2
- 2019/01/31 fix crash on x64-CPU without AVX (thanks to mortdeus)

# License

modified new BSD License
http://opensource.org/licenses/BSD-3-Clause

This library contains parts of the following software, licensed under the BSD-3-Clause license.
* [xbyak](https://github.com/herumi/xbyak)
* [cybozulib](https://github.com/herumi/cybozulib)
* [Lifted-ElGamal](https://github.com/aistcrypt/Lifted-ElGamal)

# Author

MITSUNARI Shigeo(herumi@nifty.com)

# Sponsors welcome
[GitHub Sponsor](https://github.com/sponsors/herumi)

