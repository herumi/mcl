#pragma once
/**
	@file
	@brief constant macro
	@author MITSUNARI Shigeo(@herumi)
	@license modified new BSD license
	http://opensource.org/licenses/BSD-3-Clause
*/
#include <cybozu/inttype.hpp>

#if defined(__EMSCRIPTEN__) || defined(__wasm__)
	#define MCL_SIZEOF_UNIT 4
	#define MCL_WASM32
	#define MCL_DONT_USE_MALLOC
	#define MCL_DONT_USE_THREAD
#endif

#ifndef MCL_SIZEOF_UNIT
	#if defined(CYBOZU_OS_BIT) && (CYBOZU_OS_BIT == 32)
		#define MCL_SIZEOF_UNIT 4
	#else
		#define MCL_SIZEOF_UNIT 8
	#endif
#endif

#if MCL_SIZEOF_UNIT == 8
	#define MCL_U64_TO_UNIT(x) mcl::Unit(x)
#else
	#define MCL_U64_TO_UNIT(x) mcl::Unit(x), mcl::Unit(uint64_t(x)>>32)
#endif

#ifdef MCL_STANDALONE
	#define MCL_DONT_USE_OPENSSL
	#define CYBOZU_DONT_USE_STRING
	// MCL_STANDALONE_WITH_EXCEPTION: use exception (with -fwasm-exceptions and src/wasm/eh.cpp) for she
	#ifndef MCL_STANDALONE_WITH_EXCEPTION
	#define CYBOZU_DONT_USE_EXCEPTION
	#endif
	// MCL_USE_WEB_CRYPTO_API: use env.cryptoGetRandomValues imported by glue.js
	#ifndef MCL_USE_WEB_CRYPTO_API
	#define MCL_DONT_USE_CSPRNG
	#endif
	#define MCL_DONT_USE_MALLOC
	// MCL_DONT_USE_THREAD: no thread (ec::parallelForThread is sequential and the MT functions register nothing)
	#define MCL_DONT_USE_THREAD
#endif

/*
	MCL_THREAD_POOL: the thread pool of ec::parallelForThread (src/threadpool.hpp)
	0: no pool (the threads are created and joined by each call)
	1: the pool has its own worker threads (pthread or the Windows threads); default
	2: the thread pool of the OS (Windows only; the same as 1 on the other OSes)
	always 0 if MCL_DONT_USE_THREAD is defined
*/
#ifdef MCL_DONT_USE_THREAD
	#undef MCL_THREAD_POOL
	#define MCL_THREAD_POOL 0
#endif
#ifndef MCL_THREAD_POOL
	#define MCL_THREAD_POOL 1
#endif
#if MCL_THREAD_POOL == 2 && !defined(_WIN32)
	#undef MCL_THREAD_POOL
	#define MCL_THREAD_POOL 1
#endif
#if MCL_THREAD_POOL != 0 && MCL_THREAD_POOL != 1 && MCL_THREAD_POOL != 2
	#error "MCL_THREAD_POOL must be 0, 1 or 2"
#endif

#include <stdint.h> // for uint64_t, uint8_t
#include <stddef.h> // for size_t

// check MCL_ and MCL_FP_BIT for backward compatilibity
#ifndef MCL_FP_BIT
	#define MCL_FP_BIT 384
#endif
#if defined(MCL_MAX_BIT_SIZE) && MCL_MAX_BIT_SIZE != MCL_FP_BIT
	#error "MCL_MAX_BIT_SIZE is deprecated. use MCL_FP_BIT instead of it."
#endif

#ifndef MCL_FR_BIT
	#define MCL_FR_BIT 256
#endif
/*
	MCL_USE_GRUMPKIN: define the class GG (the 2-cycle partner of a BN curve) and fix the curve
	1: BN_SNARK1 and Grumpkin (MCL_FP_BIT = MCL_FR_BIT = 256)
	2: BN382 and Grumpkin382 (MCL_FP_BIT = MCL_FR_BIT = 384)
*/
#ifndef MCL_USE_GRUMPKIN
	#define MCL_USE_GRUMPKIN 0
#endif
#if MCL_USE_GRUMPKIN < 0 || MCL_USE_GRUMPKIN > 2
	#error "MCL_USE_GRUMPKIN must be 0, 1 or 2"
#endif
#if MCL_USE_GRUMPKIN == 1 && (MCL_FP_BIT != 256 || MCL_FR_BIT != 256)
	#error "MCL_USE_GRUMPKIN=1 requires MCL_FP_BIT=256 and MCL_FR_BIT=256"
#endif
#if MCL_USE_GRUMPKIN == 2 && (MCL_FP_BIT != 384 || MCL_FR_BIT != 384)
	#error "MCL_USE_GRUMPKIN=2 requires MCL_FP_BIT=384 and MCL_FR_BIT=384"
#endif
/*
	the bit size of a, b of the fixed-width GLV split x = a + b lambda of G1 / GG (GLV1T::splitRaw in src/glv.hpp)
	192 for the 382-bit curves fixed by MCL_USE_GRUMPKIN=2, otherwise 128 (r <= 256 bits)
*/
#if MCL_USE_GRUMPKIN == 2
	#define MCL_GLV_RAW_BIT 192
#else
	#define MCL_GLV_RAW_BIT 128
#endif
/*
	the max bit size of MCL_FP_BIT and MCL_FR_BIT (= the bit size of the generated mul/sqr functions, see MCL_BINT_MUL_N)
	To enlarge it (up to 576), change MCL_BINT_MAX_BIT and BINT_MUL_N in Makefile, and run `make update_all_asm` and `make header`.
*/
#define MCL_BINT_MAX_BIT 384
#if MCL_FP_BIT > MCL_BINT_MAX_BIT || MCL_FR_BIT > MCL_BINT_MAX_BIT
	#error "MCL_FP_BIT and MCL_FR_BIT must be <= MCL_BINT_MAX_BIT (the generated bint functions support up to MCL_BINT_MUL_N units)"
#endif

#if !defined(MCL_USE_OPENSSL) && !defined(MCL_DONT_USE_OPENSSL)
	#define MCL_DONT_USE_OPENSSL
#endif

#if !defined(MCL_USE_GMP) && !defined(MCL_USE_VINT)
	#define MCL_USE_VINT
#endif

#define MCL_UNIT_BIT_SIZE (MCL_SIZEOF_UNIT * 8)
#define MCL_ROUNDUP(x, n) (((x) + (n) - 1) / (n))

#define MCL_MAX_UNIT_SIZE MCL_ROUNDUP(MCL_FP_BIT, MCL_UNIT_BIT_SIZE)
/*
	the max unit size N of the generated fixed-size bint functions
	(src/bint{32,64}.ll, src/asm/bint-x64-*, src/bint_switch.hpp)
	mclb_mul{N}, mclb_sqr{N}: N <= MCL_BINT_MUL_N (MCL_BINT_MAX_BIT bit)
	mclb_mulUnit{N}, mclb_mulUnitAdd{N}, mclb_add{N}, mclb_sub{N}, mclb_addNF{N}, mclb_subNF{N}: N <= MCL_BINT_MUL_N2 (2 MCL_BINT_MAX_BIT bit)
	Vint (include/mcl/vint.hpp) uses them with N <= MCL_MAX_UNIT_SIZE * 2 <= MCL_BINT_MUL_N2.
	BINT_MUL_N in Makefile (= MCL_BINT_MUL_N for 64-bit unit) must be the same value.
*/
#define MCL_BINT_MUL_N (MCL_BINT_MAX_BIT / MCL_UNIT_BIT_SIZE)
#define MCL_BINT_MUL_N2 (MCL_BINT_MUL_N * 2)

#if defined(__EMSCRIPTEN__) || defined(__wasm__) || defined(_M_ARM64)
	#define MCL_DONT_USE_XBYAK
#endif
#if !defined(MCL_DONT_USE_XBYAK) && (defined(_WIN64) || defined(__x86_64__)) && (MCL_SIZEOF_UNIT == 8) && !defined(MCL_STATIC_CODE)
	#define MCL_USE_XBYAK
#endif
#if defined(MCL_USE_XBYAK) || defined(MCL_STATIC_CODE)
	#define MCL_X64_ASM
#endif
/*
	MCL_USE_LLVM: use the functions of src/base{32,64}.ll.
	MCL_USE_LLVM=1 (default) on aarch64
	Define MCL_USE_LLVM=0 to disable it.
*/
#if defined(MCL_USE_LLVM) && (MCL_USE_LLVM == 0)
	#undef MCL_USE_LLVM
#elif !defined(MCL_USE_LLVM) && (defined(__aarch64__) || defined(_M_ARM64)) && (MCL_SIZEOF_UNIT == 8) && !defined(__EMSCRIPTEN__) && !defined(__wasm__)
	#define MCL_USE_LLVM 1
#endif
/*
	MCL_DIRECT_CALL: Fp/FpDbl/Fp2 call the p-fixed function pointers op_.fp_addA_ etc.
	target: Xbyak, the static code (MCL_X64_ASM), the p-fixed LLVM functions (mcl_c?_* in src/llvm_proto.hpp).
	Without it (Wasm, plain C++) the pointers would only hold trampolines to op_.fp_add(..., p) etc.,
	so the operations call those directly; one more indirect call per operation made G1/G2/pairing about 10% slower on Wasm.
*/
#if defined(MCL_X64_ASM) || (defined(MCL_USE_LLVM) && !defined(MCL_WASM32))
	#define MCL_DIRECT_CALL
#endif

#define MCL_MAX_BUF_BYTE_SIZE 64
#define MCL_MAX_HASH_BIT_SIZE 512

// define same macro in bn.h
#ifndef MCL_DLL_API
	#ifdef _WIN32
		#ifdef MCL_DONT_EXPORT
			#define MCL_DLL_API
			#define MCL_DLL_VAR
		#else
			#ifdef MCL_DLL_EXPORT
				#define MCL_DLL_API __declspec(dllexport)
				#define MCL_DLL_VAR __declspec(dllexport)
			#else
				#ifdef MCL_DLL // better
					#define MCL_DLL_API __declspec(dllimport)
					#define MCL_DLL_VAR __declspec(dllimport)
					// static data members of class templates refer to the instances in mcl.dll
					#define MCL_DLL_IMPORT_STATIC
				#else
					#define MCL_DLL_API
					#define MCL_DLL_VAR
				#endif
			#endif
		#endif
	#elif defined(__EMSCRIPTEN__) && !defined(MCL_DONT_EXPORT)
		#define MCL_DLL_API __attribute__((used))
		#define MCL_DLL_VAR // can't use the attribute
	#elif defined(__wasm__) && !defined(MCL_DONT_EXPORT)
		#define MCL_DLL_API __attribute__((visibility("default")))
		#define MCL_DLL_VAR __attribute__((visibility("default")))
	#else
		#define MCL_DLL_API
		#define MCL_DLL_VAR
	#endif
#endif
/*
	MSVC can not apply dllimport to a static data member of a class template,
	so a client of mcl.dll declares it as a reference to the instance in the DLL
	(the DLL itself and the static library declare it as an ordinary object).
*/
#ifdef MCL_DLL_IMPORT_STATIC
	#define MCL_DLL_STATIC(type) static type&
#else
	#define MCL_DLL_STATIC(type) static type
#endif
#ifndef MCL_CXX_API
	#if defined(__wasm__) || defined(__EMSCRIPTEN__)
		#define MCL_CXX_API
	#else
		#define MCL_CXX_API MCL_DLL_API
	#endif
#endif

#ifdef __cplusplus
namespace mcl {

#if MCL_SIZEOF_UNIT == 8
typedef uint64_t Unit;
#else
typedef uint32_t Unit;
#endif

const size_t UnitBitSize = sizeof(Unit) * 8;

static inline size_t roundUp(size_t x, size_t n)
{
	return (x + n - 1) / n;
}
template<size_t x, size_t n>
struct RoundUpT {
	static const size_t N = (x + n - 1) / n;
};

const size_t maxUnitSize = (MCL_FP_BIT + UnitBitSize - 1) / UnitBitSize;

} // mcl
#endif
