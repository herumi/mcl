#pragma once
/**
	@file
	@brief definition of Op
	@author MITSUNARI Shigeo(@herumi)
	@license modified new BSD license
	http://opensource.org/licenses/BSD-3-Clause
*/
#include <mcl/gmp_util.hpp>
#include <mcl/array.hpp>
#include <mcl/invmod_fwd.hpp>
#ifndef MCL_STANDALONE
#include <stdio.h>
#endif

namespace mcl {

static const int version = 0x4500; /* 0xABCD = A.BC.D */

/*
	specifies available string format mode for X::setIoMode()
	// for Fp, Fp2, Fp6, Fp12
	default(0): IoDec
	printable string(zero terminated, variable size)
	IoBin(2) | IoDec(10) | IoHex(16) | IoBinPrefix | IoHexPrefix

	byte string(not zero terminated, fixed size)
	IoArray | IoArrayRaw
	IoArray = IoSerialize

	// for Ec
	affine(0) | IoEcCompY | IoComp
	default: affine

	affine and IoEcCompY are available with ioMode for Fp
	IoSerialize ignores ioMode for Fp

	IoAuto
		dec or hex according to ios_base::fmtflags
	IoBin
		binary number([01]+)
	IoDec
		decimal number
	IoHex
		hexadecimal number([0-9a-fA-F]+)
	IoBinPrefix
		0b + <binary number>
	IoHexPrefix
		0x + <hexadecimal number>
	IoArray
		array of Unit(fixed size = Fp::getByteSize())
	IoArrayRaw
		array of Unit(fixed size = Fp::getByteSize()) without Montgomery conversion

	// for Ec::setIoMode()
	IoEcAffine(default)
	"0": infinity
	"1 <x> <y>": affine coordinate

	IoEcProj
	"4" <x> <y> <z>: projective or jacobi coordinate

	IoEcCompY
		1-bit y prepresentation of elliptic curve
		"2 <x>": compressed for even y
		"3 <x>": compressed for odd y

	IoSerialize
		if isMSBserialize(): // p is not full bit
			size = Fp::getByteSize()
			use MSB of array of x for 1-bit y for prime p where (p % 8 != 0)
			[0]: infinity
			<x>: for even y
			<x>|1: for odd y (|1 means set MSB of x)
		else:
			size = Fp::getByteSize() + 1
			[0]: infinity
			2 <x>: for even y
			3 <x>: for odd y
*/
enum IoMode {
	IoAuto = 0, // dec or hex according to ios_base::fmtflags
	IoBin = 2, // binary number without prefix
	IoDec = 10, // decimal number without prefix
	IoHex = 16, // hexadecimal number without prefix
	IoArray = 32, // array of Unit(fixed size)
	IoArrayRaw = 64, // raw array of Unit without Montgomery conversion
	IoPrefix = 128, // append '0b'(bin) or '0x'(hex)
	IoBinPrefix = IoBin | IoPrefix,
	IoHexPrefix = IoHex | IoPrefix,
	IoEcAffine = 0, // affine coordinate
	IoEcCompY = 256, // 1-bit y representation of elliptic curve
	IoSerialize = 512, // use MBS for 1-bit y
	IoFixedSizeByteSeq = IoSerialize, // obsolete
	IoEcProj = 1024, // projective or jacobi coordinate
	IoSerializeHexStr = 2048, // printable hex string
	IoEcAffineSerialize = 4096, // serialize [x:y]
	IoBigEndian = 8192 // serialize as big endian (default little endian)
};

namespace fp {

inline bool isIoSerializeMode(int ioMode)
{
	return ioMode & (IoArray | IoArrayRaw | IoSerialize | IoEcAffineSerialize | IoSerializeHexStr);
}

const size_t maxMulVecN = 32; // inner loop of mulVec

#ifndef MCL_MAX_MUL_VEC_NGLV
	#define MCL_MAX_MUL_VEC_NGLV 16
#endif
const size_t maxMulVecNGLV = MCL_MAX_MUL_VEC_NGLV; // inner loop of mulVec with GLV

struct Op;

typedef void (*void1u)(Unit*);
typedef void (*void2u)(Unit*, const Unit*);
typedef void (*void2uI)(Unit*, const Unit*, Unit);
typedef void (*void2uIu)(Unit*, const Unit*, Unit, const Unit*);
typedef void (*void2uOp)(Unit*, const Unit*, const Op&);
typedef void (*void2uIOp)(Unit*, const Unit*, Unit, const Op&);
typedef void (*void3u)(Unit*, const Unit*, const Unit*);
typedef void (*void4u)(Unit*, const Unit*, const Unit*, const Unit*);

typedef Unit (*u1uII)(Unit*, Unit, Unit);
typedef Unit (*u3u)(Unit*, const Unit*, const Unit*);
typedef size_t (*size3u)(Unit*, const Unit*, const Unit*, size_t);
typedef Unit (*u2uI)(Unit*, const Unit *, Unit);

/*
	the types of the A_ slots (fp_addA_, fp2_mulA_, ...): the functions called
	directly by Fp / FpDbl / Fp2 / Fp2Dbl with MCL_DIRECT_CALL (config.hpp)
	MCL_X64_ASM: the ABI of the Xbyak / static code functions (no p argument)
	otherwise: the p-generic LLVM functions of base{32,64}.ll, which take
	p (= op.p, rp at p[-1]) as the last argument (the C++
	fallbacks take and ignore it)
	MCL_A_PARAM is appended to the parameter list of such a function and
	MCL_A_ARG(op) to the argument list of its call.
*/
#ifdef MCL_X64_ASM
	#define MCL_A_PARAM
	#define MCL_A_ARG(op)
#else
	#define MCL_A_PARAM , const Unit *
	#define MCL_A_ARG(op) , (op).p
#endif
typedef void (*void2uA)(Unit*, const Unit* MCL_A_PARAM);
typedef void (*void3uA)(Unit*, const Unit*, const Unit* MCL_A_PARAM);
typedef void (*void2uLoop)(Unit*, const Unit*, size_t, const Unit*);

/*
	disable -Wcast-function-type
	the number of arguments of some JIT functions is smaller than that of T
*/
template<class T, class S>
T func_ptr_cast(S func)
{
	return reinterpret_cast<T>(reinterpret_cast<void*>(func));
}
struct Block {
	const Unit *p; // pointer to original FpT.v_
	size_t n;
	Unit v_[maxUnitSize];
};

enum Mode {
	FP_AUTO,
	FP_GMP,
	FP_GMP_MONT,
	FP_LLVM,
	FP_LLVM_MONT,
	FP_XBYAK
};

enum PrimeMode {
	PM_GENERIC = 0,
	PM_NIST_P192,
	PM_SECP256K1,
	PM_NIST_P521
};

#ifdef MCL_USE_XBYAK
struct FpGenerator;
MCL_CXX_API FpGenerator* createFpGenerator();
MCL_CXX_API void destroyFpGenerator(FpGenerator *fg);
#endif

struct Op {
	/*
		don't change the layout of rp and p
		asm code assumes &rp + 1 == p
	*/
	Unit rp;
	Unit p[maxUnitSize];
	size_t maxN;
	size_t N;
	size_t bitSize;
	uint32_t pmod4;
	mpz_class mp;
	mcl::Modp modp;
	mcl::SquareRoot sq;
	CYBOZU_ALIGN(8) char im[sizeof(mcl::inv::InvModT<maxUnitSize>)];
	Unit half[maxUnitSize]; // (p + 1) / 2
	Unit oneRep[maxUnitSize]; // 1(=inv R if Montgomery)
	/*
		for Montgomery
		one = 1
		R = (1 << (N * sizeof(Unit) * 8)) % p
		R2 = (R * R) % p
		R3 = RR^3
	*/
	Unit one[maxUnitSize];
	Unit R2[maxUnitSize];
	Unit R3[maxUnitSize];
#ifdef MCL_USE_XBYAK
	FpGenerator *fg;
#endif
	void3uA fp_addA_;
	void3uA fp_subA_;
	void2uA fp_negA_;
	void3uA fp_mulA_;
	void2uA fp_sqrA_;
	void2uA fp_mul2A_;
	void3uA fp2_addA_;
	void3uA fp2_subA_;
	void2uA fp2_negA_;
	void3uA fp2_mulA_;
	void2uA fp2_sqrA_;
	void2uA fp2_mul2A_;
	void3uA fpDbl_addA_;
	void3uA fpDbl_subA_;
	void2uA fpDbl_modA_;
	void3uA fp2Dbl_mulPreA_;
	void2uA fp2Dbl_sqrPreA_;
	void2uA fp2Dbl_mul_xiA_;
	bool (*fp_isZero)(const Unit*);
	void1u fp_clear;
	void2u fp_copy;
	void2u fp_shr1;
	void3u fp_neg;
	void4u fp_add;
	void4u fp_sub;
	void4u fp_mul;
	void3u fp_sqr;
	void2uLoop fp_sqrLoop; // fp_sqrLoop(z, x, n, p): z = x^(2^n) for n >= 1. 0 if not available
	void3u fp_mul2;
	void2uOp fp_invOp;
	void2uIOp fp_mulUnit; // z = x * y (Unit); Modp::mulUnitModT<N> or bint::div

	void3u fpDbl_mulPre;
	void2u fpDbl_sqrPre;
	void2uI fp_mulUnitPre; // z[N + 1] = x[N] * y

	void4u fpDbl_add;
	void4u fpDbl_sub;
	void3u fpDbl_mod;

	u3u fp_addPre; // without modulo p
	u3u fp_subPre; // without modulo p
	u3u fpDbl_addPre;
	u3u fpDbl_subPre;
	/*
		the optional SIMD kernel of FpT::innerProduct (0 if none, set by initMsm of src/msm_avx_impl.hpp)
		m = fp_innerProductPre(s, x, y, n): s[2N + 1] = sum_{i<m} x[i] y[i] as integers without the reduction
		where x and y are the arrays of n FpT and m <= n is the number of the processed elements (m may be 0)
	*/
	size3u fp_innerProductPre;
	/*
		for Fp2 = F[X] / (X^2 + u)
		x = a + bu
	*/
	int u;
	int xi_a; // xi = xi_a + i
	void2uA fp2_mul_xiA_;
	uint32_t (*hash)(void *out, uint32_t maxOutSize, const void *msg, size_t msgSize);

	PrimeMode primeMode;
	int pId; // the id of p in src/prime_tbl.hpp, 0 if p is not in it
	int ioMode_;
	bool isFullBit; // true if bitSize % unitSize == 0
	bool isLtQuad; // true if (bitSize % unitSize) <= unitSize - 2
	bool isMont; // true if use Montgomery
	bool isFastMod; // true if modulo is fast
	bool ETHserialization_;

	Op()
	{
		clear();
	}
	~Op()
	{
#ifdef MCL_USE_XBYAK
		destroyFpGenerator(fg);
#endif
	}
	void clear()
	{
		rp = 0;
		memset(p, 0, sizeof(p));
		maxN = 0;
		N = 0;
		bitSize = 0;
		pmod4 = 0;
		mp = 0;
		sq.clear();
		// fg is not set
		memset(half, 0, sizeof(half));
		memset(oneRep, 0, sizeof(oneRep));
		memset(one, 0, sizeof(one));
		memset(R2, 0, sizeof(R2));
		memset(R3, 0, sizeof(R3));
		fp_addA_ = 0;
		fp_subA_ = 0;
		fp_negA_ = 0;
		fp_mulA_ = 0;
		fp_sqrA_ = 0;
		fp_mul2A_ = 0;
		fp2_addA_ = 0;
		fp2_subA_ = 0;
		fp2_negA_ = 0;
		fp2_mulA_ = 0;
		fp2_sqrA_ = 0;
		fp2_mul2A_ = 0;
		fpDbl_addA_ = 0;
		fpDbl_subA_ = 0;
		fpDbl_modA_ = 0;
		fp2Dbl_mulPreA_ = 0;
		fp2Dbl_sqrPreA_ = 0;
		fp2Dbl_mul_xiA_ = 0;
		fp_isZero = 0;
		fp_clear = 0;
		fp_copy = 0;
		fp_shr1 = 0;
		fp_neg = 0;
		fp_add = 0;
		fp_sub = 0;
		fp_mul = 0;
		fp_sqr = 0;
		fp_sqrLoop = 0;
		fp_mul2 = 0;
		fp_invOp = 0;
		fp_mulUnit = 0;

		fpDbl_mulPre = 0;
		fpDbl_sqrPre = 0;
		fp_mulUnitPre = 0;

		fpDbl_add = 0;
		fpDbl_sub = 0;
		fpDbl_mod = 0;

		fp_addPre = 0;
		fp_subPre = 0;
		fpDbl_addPre = 0;
		fpDbl_subPre = 0;
		fp_innerProductPre = 0;

		u = 0;
		xi_a = 0;
		fp2_mul_xiA_ = 0;
		hash = 0;

		primeMode = PM_GENERIC;
		pId = 0;
		ioMode_ = IoAuto;
		isFullBit = false;
		isLtQuad = false;
		isMont = false;
		isFastMod = false;
		ETHserialization_ = false;
	}
	void fromMont(Unit* y, const Unit *x) const
	{
		/*
			M(x, y) = xyR^-1
			y = M(x, 1) = xR^-1
		*/
		fp_mul(y, x, one, p);
	}
	void toMont(Unit* y, const Unit *x) const
	{
		/*
			y = M(x, R2) = xR^2 R^-1 = xR
		*/
		fp_mul(y, x, R2, p);
	}
	MCL_CXX_API bool init(const mpz_class& p, int u, int xi_a, int tag, size_t sizeofF);
private:
	Op(const Op&);
	void operator=(const Op&);
};

inline const char* getIoSeparator(int ioMode)
{
	return (ioMode & (IoArray | IoArrayRaw | IoSerialize | IoSerializeHexStr | IoEcAffineSerialize)) ? "" : " ";
}

#ifndef CYBOZU_DONT_USE_STRING
inline int detectIoMode(int ioMode, const std::ios_base& ios)
{
	if (ioMode & ~IoPrefix) return ioMode;
	// IoAuto or IoPrefix
	const std::ios_base::fmtflags f = ios.flags();
	assert(!(f & std::ios_base::oct));
	ioMode |= (f & std::ios_base::hex) ? IoHex : 0;
	if (f & std::ios_base::showbase) {
		ioMode |= IoPrefix;
	}
	return ioMode;
}

#endif

} } // mcl::fp

namespace mcl { namespace ec {

// the parallel-for of mulVec / powVec / millerLoopVec: see "multi-scalar multiplication" in api.md
typedef void (*ParallelForTask)(size_t begin, size_t end, size_t tid, void *arg);
typedef void (*ParallelForFunc)(ParallelForTask task, void *arg, size_t n);
MCL_CXX_API void setParallelFor(ParallelForFunc f, size_t maxThreads);
MCL_CXX_API ParallelForFunc getParallelFor(size_t *pMaxThreads = 0);
// the threads of the OS (the maxThreads of setParallelFor / nt threads)
MCL_CXX_API void parallelForThread(ParallelForTask task, void *arg, size_t n);
MCL_CXX_API void parallelForThreadN(ParallelForTask task, void *arg, size_t n, size_t nt);
/*
	free the work buffers which mulVec keeps for the next call (the split scalars, the converted points and the bucket tables of the threads:
	about the peak work size of the largest mulVec so far, see src/msm_slot.hpp). they are allocated again by the next mulVec.
	the buffers of a mulVec running on another thread are not freed (they are kept by that call).
*/
MCL_CXX_API void freeMulVecBuffer();

// the parallel-for to use (f = 0 or maxThreads <= 1: sequential), passed to the library by mulVecMT etc.
struct ParallelFor {
	ParallelForFunc f;
	size_t maxThreads;
	static ParallelFor seq()
	{
		ParallelFor par;
		par.f = 0;
		par.maxThreads = 1;
		return par;
	}
	bool isParallel() const { return f != 0 && maxThreads > 1; }
	void run(ParallelForTask task, void *arg, size_t n) const
	{
		if (f == parallelForThread) {
			parallelForThreadN(task, arg, n, maxThreads);
		} else if (f) {
			f(task, arg, n);
		} else {
			if (n > 0) task(0, n, 0, arg);
		}
	}
};
// sequential if cpuN = 1, otherwise the registered parallel-for if any, otherwise parallelForThread with cpuN threads (the number of the processors if cpuN = 0)
MCL_CXX_API ParallelFor getParallelForOrThread(size_t cpuN);

} } // mcl::ec

