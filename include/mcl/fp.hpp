#pragma once
/**
	@file
	@brief finite field class
	@author MITSUNARI Shigeo(@herumi)
	@license modified new BSD license
	http://opensource.org/licenses/BSD-3-Clause
*/
#include <mcl/config.hpp>
#if defined(__clang__) && defined(_MSC_VER) && !defined(MCL_DLL_EXPORT) && !defined(MCL_DLL_IMPORT_STATIC)
	// clang-cl: FpT::op_ is defined only in the library (see the comment at the definition below)
	#pragma clang diagnostic ignored "-Wundefined-var-template"
#endif
#ifndef CYBOZU_DONT_USE_STRING
#include <iosfwd>
#endif
#ifdef _MSC_VER
	#pragma warning(push)
	#pragma warning(disable : 4127)
	#pragma warning(disable : 4458)
	#ifndef NOMINMAX
		#define NOMINMAX
	#endif
#endif
#include <cybozu/hash.hpp>
#include <cybozu/stream.hpp>
#include <mcl/op.hpp>
#include <mcl/util.hpp>
#include <mcl/operator.hpp>
#include <mcl/conversion.hpp>

namespace mcl {

namespace fp {

MCL_CXX_API uint64_t getUint64(bool *pb, const fp::Block& b);
MCL_CXX_API int64_t getInt64(bool *pb, fp::Block& b, const fp::Op& op);
// return the pointer to FpT<tag, maxBitSize>::op_ in the library (for MCL_DLL_IMPORT_STATIC)
MCL_CXX_API Op* getOpPtr(int tag, size_t maxBitSize);

const char *ModeToStr(Mode mode);

Mode StrToMode(const char *s);

#ifndef CYBOZU_DONT_USE_STRING
inline Mode StrToMode(const std::string& s)
{
	return StrToMode(s.c_str());
}
#endif

MCL_CXX_API bool isEnableJIT(); // 1st call is not threadsafe

MCL_CXX_API uint32_t sha256(void *out, uint32_t maxOutSize, const void *msg, size_t msgSize);
MCL_CXX_API uint32_t sha512(void *out, uint32_t maxOutSize, const void *msg, size_t msgSize);

// draft-07 outSize = 128 or 256
MCL_CXX_API void expand_message_xmd(uint8_t out[], size_t outSize, const void *msg, size_t msgSize, const void *dst, size_t dstSize);

namespace local {

inline void byteSwap(uint8_t *x, size_t n)
{
	for (size_t i = 0; i < n / 2; i++) {
		fp::swap_(x[i], x[n - 1 - i]);
	}
}

} // mcl::fp::local

} // mcl::fp

template<int tag, size_t maxBitSize>
class FpT : public fp::Serializable<FpT<tag, maxBitSize>,
	fp::Operator<FpT<tag, maxBitSize> > > {
	typedef fp::Operator<FpT<tag, maxBitSize> > Operator;
	typedef fp::Serializable<FpT<tag, maxBitSize>, Operator> Serializer;
public:
	static const size_t maxSize = (maxBitSize + UnitBitSize - 1) / UnitBitSize;
private:
	Unit v_[maxSize];
	MCL_DLL_STATIC(fp::Op) op_;
	friend class FpDbl;
	friend class Fp2;
	template<class Fp> friend struct Fp6T;
	static inline void addA(Unit *z, const Unit *x, const Unit *y MCL_A_PARAM)
	{
		op_.fp_add(z, x, y, op_.p);
	}
	static inline void subA(Unit *z, const Unit *x, const Unit *y MCL_A_PARAM)
	{
		op_.fp_sub(z, x, y, op_.p);
	}
	static inline void negA(Unit *y, const Unit *x MCL_A_PARAM)
	{
		op_.fp_neg(y, x, op_.p);
	}
	static inline void mulA(Unit *z, const Unit *x, const Unit *y MCL_A_PARAM)
	{
		op_.fp_mul(z, x, y, op_.p);
	}
	static inline void sqrA(Unit *y, const Unit *x MCL_A_PARAM)
	{
		op_.fp_sqr(y, x, op_.p);
	}
	static inline void mul2A(Unit *y, const Unit *x MCL_A_PARAM)
	{
//		op_.fp_mul2(y, x, op_.p);
		op_.fp_add(y, x, x, op_.p);
	}
public:
	typedef FpT<tag, maxBitSize> BaseFp;
	// return pointer to array v_[]
	const Unit *getUnit() const { return v_; }
	FpT* getFp0() { return this; }
	const FpT* getFp0() const { return this; }
	static inline size_t getUnitSize() { return op_.N; }
	static inline size_t getBitSize() { return op_.bitSize; }
	static inline size_t getByteSize() { return (op_.bitSize + 7) / 8; }
	static inline const fp::Op& getOp() { return op_; }
	static inline fp::Op& getOpNonConst() { return op_; }
	void dump() const
	{
		bint::dump(v_, op_.N);
	}
	/*
		xi_a is used for Fp2::mul_xi(), where xi = xi_a + i and i^2 = -u
		if u = 0 then asm functions for Fp2 are not generated.
	*/
	static inline void init(bool *pb, const mpz_class& p, int u = 0, int xi_a = 0)
	{
		*pb = op_.init(p, u, xi_a, tag, sizeof(FpT));
#ifdef MCL_DUMP_JIT
		return;
#endif
		if (!*pb) return;
		{ // set oneRep
			FpT& one = *reinterpret_cast<FpT*>(op_.oneRep);
			one.clear();
			one.v_[0] = 1;
			one.toMont();
		}
		{ // set half
			mpz_class half = (op_.mp + 1) / 2;
			gmp::getArray(pb, op_.half, op_.N, half);
			if (!*pb) return;
		}
		if (op_.fp_addA_ == 0) {
			op_.fp_addA_ = addA;
		}
		if (op_.fp_subA_ == 0) {
			op_.fp_subA_ = subA;
		}
		if (op_.fp_negA_ == 0) {
			op_.fp_negA_ = negA;
		}
		if (op_.fp_mulA_ == 0) {
			op_.fp_mulA_ = mulA;
		}
		if (op_.fp_sqrA_ == 0) {
			op_.fp_sqrA_ = sqrA;
		}
		if (op_.fp_mul2A_ == 0) {
			op_.fp_mul2A_ = mul2A;
		}
		*pb = true;
	}
	static inline void init(bool *pb, const char *mstr, int u = 0, int xi_a = 0)
	{
		mpz_class p;
		gmp::setStr(pb, p, mstr);
		if (!*pb) return;
		init(pb, p, u, xi_a);
	}
	static inline size_t getModulo(char *buf, size_t bufSize)
	{
		return gmp::getStr(buf, bufSize, op_.mp);
	}
	static inline bool isFullBit() { return op_.isFullBit; }
	/*
		binary patter of p
		@note the value of p is zero
	*/
	static inline const FpT& getP()
	{
		return *reinterpret_cast<const FpT*>(op_.p);
	}
	bool isOdd() const
	{
		fp::Block b;
		getBlock(b);
		return (b.p[0] & 1) == 1;
	}
	static inline bool squareRoot(FpT& y, const FpT& x)
	{
		return op_.sq.get(y, x);
	}
	/*
		y is one of the square roots of x.
		the same as squareRoot for FpT (see Fp2::squareRootAny)
	*/
	static inline bool squareRootAny(FpT& y, const FpT& x)
	{
		return squareRoot(y, x);
	}
	FpT() {}
	FpT(const FpT& x)
	{
		op_.fp_copy(v_, x.v_);
	}
	FpT& operator=(const FpT& x)
	{
		op_.fp_copy(v_, x.v_);
		return *this;
	}
	void clear()
	{
		op_.fp_clear(v_);
	}
	FpT(int64_t x) { operator=(x); }
	FpT& operator=(int64_t x)
	{
		if (x == 1) {
			op_.fp_copy(v_, op_.oneRep);
		} else {
			clear();
			if (x) {
				uint64_t y = fp::abs_(x);
				if (sizeof(Unit) == 8) {
					v_[0] = y;
				} else {
					v_[0] = (uint32_t)y;
					v_[1] = (uint32_t)(y >> 32);
				}
				if (x < 0) neg(*this, *this);
				toMont();
			}
		}
		return *this;
	}
	static inline bool isMont() { return op_.isMont; }
	/*
		convert normal value to Montgomery value
		do nothing is !isMont()
	*/
	void toMont()
	{
		if (isMont()) op_.toMont(v_, v_);
	}
	/*
		convert Montgomery value to normal value
		do nothing is !isMont()
	*/
	void fromMont()
	{
		if (isMont()) op_.fromMont(v_, v_);
	}
	// deny a string with large length even if the value is in Fp
	template<class InputStream>
	void load(bool *pb, InputStream& is, int ioMode)
	{
		bool isMinus = false;
		*pb = false;
		if (fp::isIoSerializeMode(ioMode)) {
			const size_t n = getByteSize();
			uint8_t *buf = (uint8_t*)CYBOZU_ALLOCA(n);
			size_t readSize;
			if (ioMode & IoSerializeHexStr) {
				readSize = mcl::fp::readHexStr(buf, n, is);
			} else {
				readSize = cybozu::readSome(buf, n, is);
			}
			if (readSize != n) return;
			if ((getETHserialization() || (ioMode & IoBigEndian)) && ioMode & (IoArray | IoSerialize | IoSerializeHexStr)) {
				fp::local::byteSwap(buf, n);
			}
			fp::convertArrayAsLE(v_, op_.N, buf, n);
		} else {
			char buf[sizeof(*this) * 8 + 2]; // '0b' + max binary format length
			size_t n = fp::local::loadWord(buf, sizeof(buf), is);
			if (n == 0) return;
			n = fp::strToArray(&isMinus, v_, op_.N, buf, n, ioMode);
			if (n == 0) return;
			bint::clearN(v_ + n, op_.N - n);
		}
		if (bint::cmpGeN(v_, op_.p, op_.N)) {
			return;
		}
		if (isMinus) {
			neg(*this, *this);
		}
		if (!(ioMode & IoArrayRaw)) {
			toMont();
		}
		*pb = true;
	}
	template<class OutputStream>
	void save(bool *pb, OutputStream& os, int ioMode) const
	{
		const size_t n = getByteSize();
		if (fp::isIoSerializeMode(ioMode)) {
			const size_t xn = sizeof(Unit) * op_.N;
			uint8_t *x = (uint8_t*)CYBOZU_ALLOCA(xn);
			if (ioMode & IoArrayRaw) {
				fp::convertArrayAsLE(x, xn, v_, op_.N);
				cybozu::write(pb, os, x, n);
			} else {
				fp::Block b;
				getBlock(b);
				fp::convertArrayAsLE(x, xn, b.p, b.n);
				if ((getETHserialization() || (ioMode & IoBigEndian)) && ioMode & (IoArray | IoSerialize | IoSerializeHexStr)) {
					fp::local::byteSwap(x, n);
				}
				if (ioMode & IoSerializeHexStr) {
					mcl::fp::writeHexStr(pb, os, x, n);
				} else {
					cybozu::write(pb, os, x, n);
				}
			}
			return;
		}
		fp::Block b;
		getBlock(b);
		// use low 8-bit ioMode for (base, withPrefix)
		char buf[2048];
		size_t len = mcl::fp::arrayToStr(buf, sizeof(buf), b.p, b.n, ioMode & 31, (ioMode & IoPrefix) != 0);
		if (len == 0) {
			*pb = false;
			return;
		}
		cybozu::write(pb, os, buf + sizeof(buf) - len, len);
	}
	/*
		treat x as little endian
		if x >= p then error
	*/
	template<class S>
	void setArray(bool *pb, const S *x, size_t n)
	{
		if (!fp::convertArrayAsLE(v_, op_.N, x, n)) {
			*pb = false;
			return;
		}
		if (bint::cmpGeN(v_, op_.p, op_.N)) {
			*pb = false;
			return;
		}
		*pb = true;
		toMont();
	}
	/*
		set x[0..N) as the internal representation without Montgomery conversion where N = getUnitSize()
		return false and do nothing if x >= p (no exception version because this must be used carefully)
		The value is x R^-1 mod p if isMont() where R = 2^(N * sizeof(Unit) * 8), so it depends on the size of Unit
		unless the bit size of p rounded up to 32 and to 64 are the same (e.g., BN254, BLS12-381).
	*/
	bool setArrayRaw(const Unit *x)
	{
		if (bint::cmpGeN(x, op_.p, op_.N)) return false;
		bint::copyN(v_, x, op_.N);
		return true;
	}
	/*
		treat x as little endian
		x &= (1 << bitLen) = 1
		x &= (1 << (bitLen - 1)) - 1 if x >= p
	*/
	template<class S>
	void setArrayMask(const S *x, size_t n)
	{
		const size_t dstByte = sizeof(Unit) * op_.N;
		if (sizeof(S) * n > dstByte) {
			n = dstByte / sizeof(S);
		}
		bool b = fp::convertArrayAsLE(v_, op_.N, x, n);
		assert(b);
		(void)b;
		bint::maskN(v_, op_.N, op_.bitSize);
		if (bint::cmpGeN(v_, op_.p, op_.N)) {
			bint::maskN(v_, op_.N, op_.bitSize - 1);
		}
		toMont();
	}
	/*
		set (x as little endian) % p
		error if size of x > MCL_MAX_BUF_BYTE_SIZE
	*/
	void setArrayMod(bool *pb, const uint8_t *x, size_t n)
	{
		if (n > MCL_MAX_BUF_BYTE_SIZE) {
			*pb = false;
			return;
		}
		const size_t tN = MCL_MAX_BUF_BYTE_SIZE / sizeof(Unit);
		Unit t[tN];
		fp::convertArrayAsLE(t, tN, x, n); // the rest is filled with zero
		setArrayMod(pb, t, (n + sizeof(Unit) - 1) / sizeof(Unit));
	}
	void setArrayMod(bool *pb, const Unit *x, size_t n)
	{
		if (sizeof(Unit) * n > MCL_MAX_BUF_BYTE_SIZE) {
			*pb = false;
			return;
		}
		if (!op_.modp.modp(v_, x, n)) {
			mpz_class mx;
			gmp::setArray(pb, mx, x, n);
			if (!*pb) return;
			mx %= op_.mp;
			gmp::getArray(pb, v_, op_.N, mx);
			if (!*pb) return;
		}
		*pb = true;
		toMont();
	}
	void getBlock(fp::Block& b) const
	{
		b.n = op_.N;
		if (isMont()) {
			op_.fromMont(b.v_, v_);
			b.p = &b.v_[0];
		} else {
			b.p = &v_[0];
		}
	}
	// u must be the array of the length getUnitSize() (= op_.N)
	void getUnitArray(Unit *u) const
	{
		if (isMont()) {
			op_.fromMont(u, v_);
		} else {
			bint::copyN(u, v_, op_.N);
		}
	}
	// u must be the array of the length getUnitSize() (= op_.N)
	// u[] must be less than p
	void setUnitArray(const Unit *u)
	{
		if (isMont()) {
			op_.toMont(v_, u);
		} else {
			bint::copyN(v_, u, op_.N);
		}
	}
	/*
		write a value with little endian
		write buf[0] = 0 and return 1 if the value is 0
		return written size if success else 0
	*/
	size_t getLittleEndian(uint8_t *buf, size_t maxN) const
	{
		fp::Block b;
		getBlock(b);
		size_t n = sizeof(Unit) * b.n;
		uint8_t *t = (uint8_t*)CYBOZU_ALLOCA(n);
		if (!fp::convertArrayAsLE(t, n, b.p, b.n)) {
			return 0;
		}
		while (n > 0) {
			if (t[n - 1]) break;
			n--;
		}
		if (n == 0) n = 1; // zero
		if (maxN < n) return 0;
		bint::copyN(buf, t, n);
		return n;
	}
	/*
		set (little endian % p)
	*/
	void setLittleEndianMod(bool *pb, const uint8_t *x, size_t xn)
	{
		setArrayMod(pb, x, xn);
	}
	/*
		set (big endian % p)
	*/
	void setBigEndianMod(bool *pb, const uint8_t *x, size_t xn)
	{
		if (xn > MCL_MAX_BUF_BYTE_SIZE) {
			*pb = false;
			return;
		}
		uint8_t swapX[MCL_MAX_BUF_BYTE_SIZE];
		for (size_t i = 0; i < xn; i++) {
			swapX[xn - 1 - i] = x[i];
		}
		setArrayMod(pb, swapX, xn);
	}
	void setByCSPRNG(bool *pb, fp::RandGen rg = fp::RandGen())
	{
		if (rg.isZero()) rg = fp::RandGen::get();
		/*
			read (bitSize + 128) bits and reduce them mod p.
			The statistical distance from the uniform distribution is less than 2^-128.
			(setArrayMask is not uniform: some values appear twice as often as the others)
			bitSize <= MCL_BINT_MAX_BIT, so n <= MCL_MAX_BUF_BYTE_SIZE
		*/
		uint8_t x[MCL_MAX_BUF_BYTE_SIZE];
		const size_t n = (op_.bitSize + 128 + 7) / 8;
		if (n > sizeof(x)) {
			*pb = false;
			return;
		}
		rg.read(pb, x, n); // byte size
		if (!*pb) return;
		setArrayMod(pb, x, n);
	}
#ifndef CYBOZU_DONT_USE_EXCEPTION
	void setLittleEndianMod(const uint8_t *buf, size_t bufSize)
	{
		bool b;
		setLittleEndianMod(&b, buf, bufSize);
		if (!b) throw cybozu::Exception("setLittleEndianMod");
	}
	void setBigEndianMod(const uint8_t *buf, size_t bufSize)
	{
		bool b;
		setBigEndianMod(&b, buf, bufSize);
		if (!b) throw cybozu::Exception("setBigEndianMod");
	}
	void setByCSPRNG(fp::RandGen rg = fp::RandGen())
	{
		bool b;
		setByCSPRNG(&b, rg);
		if (!b) throw cybozu::Exception("setByCSPRNG");
	}
#endif
	void setRand(fp::RandGen rg = fp::RandGen()) // old api
	{
		setByCSPRNG(rg);
	}
	/*
		x = SHA-256(msg) as little endian
		p = order of a finite field
		L = bit size of p
		x &= (1 << L) - 1
		if (x >= p) x &= (1 << (L - 1)) - 1
	*/
	void setHashOf(const void *msg, size_t msgSize)
	{
		uint8_t buf[MCL_MAX_HASH_BIT_SIZE / 8];
		uint32_t size = op_.hash(buf, static_cast<uint32_t>(sizeof(buf)), msg, msgSize);
		setArrayMask(buf, size);
	}
	void getMpz(bool *pb, mpz_class& x) const
	{
		fp::Block b;
		getBlock(b);
		gmp::setArray(pb, x, b.p, b.n);
	}
	void setMpz(bool *pb, const mpz_class& x)
	{
		if (x < 0) {
			*pb = false;
			return;
		}
		setArrayMod(pb, gmp::getUnit(x), gmp::getUnitSize(x));
	}
	static void add(FpT& z, const FpT& x, const FpT& y)
	{
#ifdef MCL_DIRECT_CALL
		op_.fp_addA_(z.v_, x.v_, y.v_ MCL_A_ARG(op_));
#else
		op_.fp_add(z.v_, x.v_, y.v_, op_.p);
#endif
	}
	static void sub(FpT& z, const FpT& x, const FpT& y)
	{
#ifdef MCL_DIRECT_CALL
		op_.fp_subA_(z.v_, x.v_, y.v_ MCL_A_ARG(op_));
#else
		op_.fp_sub(z.v_, x.v_, y.v_, op_.p);
#endif
	}
	static void neg(FpT& y, const FpT& x)
	{
#ifdef MCL_DIRECT_CALL
		op_.fp_negA_(y.v_, x.v_ MCL_A_ARG(op_));
#else
		op_.fp_neg(y.v_, x.v_, op_.p);
#endif
	}
	static void mul(FpT& z, const FpT& x, const FpT& y)
	{
#ifdef MCL_DIRECT_CALL
		op_.fp_mulA_(z.v_, x.v_, y.v_ MCL_A_ARG(op_));
#else
		op_.fp_mul(z.v_, x.v_, y.v_, op_.p);
#endif
	}
	static void sqr(FpT& y, const FpT& x)
	{
#ifdef MCL_DIRECT_CALL
		op_.fp_sqrA_(y.v_, x.v_ MCL_A_ARG(op_));
#else
		op_.fp_sqr(y.v_, x.v_, op_.p);
#endif
	}
	/*
		y = x^(2^n) for n >= 1 (n is not checked)
	*/
	static void sqrLoop(FpT& y, const FpT& x, size_t n)
	{
		if (op_.fp_sqrLoop) {
			op_.fp_sqrLoop(y.v_, x.v_, n, op_.p);
			return;
		}
		sqr(y, x);
		for (size_t i = 1; i < n; i++) {
			sqr(y, y);
		}
	}
	static void mul2(FpT& y, const FpT& x)
	{
#ifdef MCL_DIRECT_CALL
		op_.fp_mul2A_(y.v_, x.v_ MCL_A_ARG(op_));
#else
		op_.fp_add(y.v_, x.v_, x.v_, op_.p);
#endif
	}
	static void mul9(FpT& y, const FpT& x)
	{
		mulUnit(y, x, 9);
	}
	static inline void addPre(FpT& z, const FpT& x, const FpT& y) { op_.fp_addPre(z.v_, x.v_, y.v_); }
	static inline void subPre(FpT& z, const FpT& x, const FpT& y) { op_.fp_subPre(z.v_, x.v_, y.v_); }
	static inline void mulUnit(FpT& z, const FpT& x, const Unit y)
	{
		// the add chain of mulSmallUnit beats fp_mulUnit (Modp::mulUnitModT) only for y <= 4
		if (y <= 4 && mcl::fp::mulSmallUnit(z, x, y)) return;
		op_.fp_mulUnit(z.v_, x.v_, y, op_);
	}
	// alias of mulUnit
	static inline void mulSmall(FpT& z, const FpT& x, const uint32_t y) { mulUnit(z, x, y); }
	/*
		z = sum_{i<n} xVec[i] yVec[i]
		z = 0 if n = 0. z may be an element of xVec or yVec.
		The products of 2N units are added without the reduction and the sum is reduced only once.
		The sum is computed by the SIMD kernel if op_.fp_innerProductPre is set (AVX-512 IFMA / AVX-IFMA, see src/msm_avx_impl.hpp).
		A simple loop is used for small n, and if Fp is not in the Montgomery form or Modp does not support p (e.g., secp256k1).
	*/
	static inline void innerProduct(FpT& z, const FpT *xVec, const FpT *yVec, size_t n)
	{
		if (n < 4 || !isMont() || op_.modp.N == 0) {
			FpT sum, v;
			sum.clear();
			for (size_t i = 0; i < n; i++) {
				mul(v, xVec[i], yVec[i]);
				add(sum, sum, v);
			}
			z = sum;
			return;
		}
		const size_t N = op_.N;
		const size_t N2 = N * 2;
		const bint::void_ppp mul = bint::get_mul(N);
		const bint::u_ppp add = bint::get_add(N2);
		Unit s[maxSize * 2 + 1];
		Unit t[maxSize * 2];
		size_t i = 0;
		if (op_.fp_innerProductPre) {
			// the SIMD kernel processes the first i elements (i may be 0)
			i = op_.fp_innerProductPre(s, xVec[0].v_, yVec[0].v_, n);
		} else {
			bint::clearN(s, N2 + 1);
		}
		Unit c = s[N2];
		for (; i < n; i++) {
			mul(t, xVec[i].v_, yVec[i].v_);
			c += add(s, s, t);
		}
		s[N2] = c;
		/*
			s = H R + L where R = 2^(N * UnitBitSize), L = s[0, N) and H = s[N, 2N]
			h = H mod p, then h R + L < p R is the input of the Montgomery reduction
		*/
		op_.modp.modp(t, s + N, N + 1);
		bint::copyN(s + N, t, N);
		op_.fpDbl_mod(z.v_, s, op_.p);
	}
	// zVec[i] += xVec[i] * y: see api.md
	static inline void mulAddVec(FpT *zVec, const FpT *xVec, const FpT& y, size_t n)
	{
		if (n == 0) return;
		const FpT yy = y; // y may be changed by the update of zVec
		size_t i = 0;
		if (op_.fp_mulAddVec) {
			i = op_.fp_mulAddVec(zVec[0].v_, xVec[0].v_, yy.v_, n);
		}
		FpT t;
		for (; i < n; i++) {
			mul(t, xVec[i], yy);
			add(zVec[i], zVec[i], t);
		}
	}
	// zVec[i] += (xVec[i] - zVec[i]) * y: see api.md
	static inline void lerpVec(FpT *zVec, const FpT *xVec, const FpT& y, size_t n)
	{
		if (n == 0) return;
		const FpT yy = y; // y may be changed by the update of zVec
		size_t i = 0;
		if (op_.fp_lerpVec) {
			i = op_.fp_lerpVec(zVec[0].v_, xVec[0].v_, yy.v_, n);
		}
		FpT t;
		for (; i < n; i++) {
			sub(t, xVec[i], zVec[i]);
			mul(t, t, yy);
			add(zVec[i], zVec[i], t);
		}
	}
	static inline void inv(FpT& y, const FpT& x)
	{
		assert(!x.isZero());
		op_.fp_invOp(y.v_, x.v_, op_);
	}
	static inline void divBy2(FpT& y, const FpT& x)
	{
		bool odd = (x.v_[0] & 1) != 0;
		op_.fp_shr1(y.v_, x.v_);
		if (odd) {
			op_.fp_addPre(y.v_, y.v_, op_.half);
		}
	}
	static inline void divBy4(FpT& y, const FpT& x)
	{
		divBy2(y, x); // QQQ: optimize later
		divBy2(y, y);
	}
	bool isZero() const { return op_.fp_isZero(v_); }
	bool isOne() const { return bint::cmpEqN(v_, op_.oneRep, op_.N); }
	static const inline FpT& one() { return *reinterpret_cast<const FpT*>(op_.oneRep); }
	/*
		half = (p + 1) / 2
		return true if half <= x < p
		return false if 0 <= x < half
	*/
	bool isNegative() const
	{
		fp::Block b;
		getBlock(b);
		return bint::cmpGeN(b.p, op_.half, op_.N);
	}
	bool isValid() const
	{
		return bint::cmpLtN(v_, op_.p, op_.N);
	}
	uint64_t getUint64(bool *pb) const
	{
		fp::Block b;
		getBlock(b);
		return fp::getUint64(pb, b);
	}
	int64_t getInt64(bool *pb) const
	{
		fp::Block b;
		getBlock(b);
		return fp::getInt64(pb, b, op_);
	}
	bool operator==(const FpT& rhs) const { return bint::cmpEqN(v_, rhs.v_, op_.N); }
	bool operator!=(const FpT& rhs) const { return !operator==(rhs); }
	/*
		@note
		this compare functions is slow because of calling mul if isMont is true.
	*/
	static inline int compare(const FpT& x, const FpT& y)
	{
		fp::Block xb, yb;
		x.getBlock(xb);
		y.getBlock(yb);
		return bint::cmpN(xb.p, yb.p, op_.N);
	}
	bool isLess(const FpT& rhs) const
	{
		fp::Block xb, yb;
		getBlock(xb);
		rhs.getBlock(yb);
		return bint::cmpLtN(xb.p, yb.p, op_.N);
	}
	bool operator<(const FpT& rhs) const { return isLess(rhs); }
	bool operator>=(const FpT& rhs) const { return !operator<(rhs); }
	bool operator>(const FpT& rhs) const { return rhs < *this; }
	bool operator<=(const FpT& rhs) const { return !operator>(rhs); }
	/*
		@note
		return unexpected order if isMont is set.
	*/
	static inline int compareRaw(const FpT& x, const FpT& y)
	{
		return bint::cmpN(x.v_, y.v_, op_.N);
	}
	bool isLessRaw(const FpT& rhs) const
	{
		return bint::cmpLtN(v_, rhs.v_, op_.N);
	}
	/*
		set IoMode for operator<<(), or operator>>()
	*/
	static inline void setIoMode(int ioMode)
	{
		op_.ioMode_ = ioMode;
	}
	static void setETHserialization(bool ETHserialization)
	{
		op_.ETHserialization_ = ETHserialization;
	}
	static bool getETHserialization()
	{
		return op_.ETHserialization_;
	}
	static inline int getIoMode() { return op_.ioMode_; }
	static inline size_t getModBitLen() { return getBitSize(); }
	static inline void setHashFunc(uint32_t hash(void *out, uint32_t maxOutSize, const void *msg, size_t msgSize))
	{
		op_.hash = hash;
	}
#ifndef CYBOZU_DONT_USE_STRING
	explicit FpT(const std::string& str, int base = 0)
	{
		Serializer::setStr(str, base);
	}
	static inline void getModulo(std::string& pstr)
	{
		gmp::getStr(pstr, op_.mp);
	}
	static std::string getModulo()
	{
		std::string s;
		getModulo(s);
		return s;
	}
	void setHashOf(const std::string& msg)
	{
		setHashOf(msg.data(), msg.size());
	}
	friend inline std::ostream& operator<<(std::ostream& os, const FpT& self)
	{
		self.save(os, fp::detectIoMode(getIoMode(), os));
		return os;
	}
	friend inline std::istream& operator>>(std::istream& is, FpT& self)
	{
		self.load(is, fp::detectIoMode(getIoMode(), is));
		return is;
	}
#endif
#ifndef CYBOZU_DONT_USE_EXCEPTION
	static inline void init(const mpz_class& p, int u = 0, int xi_a = 0)
	{
		bool b;
		init(&b, p, u, xi_a);
		if (!b) throw cybozu::Exception("Fp:init");
	}
	static inline void init(const char *pStr, int u = 0, int xi_a = 0)
	{
		bool b;
		init(&b, pStr, u, xi_a);
		if (!b) throw cybozu::Exception("Fp:init");
	}
	template<class OutputStream>
	void save(OutputStream& os, int ioMode = IoSerialize) const
	{
		bool b;
		save(&b, os, ioMode);
		if (!b) throw cybozu::Exception("fp:save") << ioMode;
	}
	template<class InputStream>
	void load(InputStream& is, int ioMode = IoSerialize)
	{
		bool b;
		load(&b, is, ioMode);
		if (!b) throw cybozu::Exception("fp:load") << ioMode;
	}
	/*
		throw exception if x >= p
	*/
	template<class S>
	void setArray(const S *x, size_t n)
	{
		bool b;
		setArray(&b, x, n);
		if (!b) throw cybozu::Exception("Fp:setArray");
	}
	void setMpz(const mpz_class& x)
	{
		bool b;
		setMpz(&b, x);
		if (!b) throw cybozu::Exception("Fp:setMpz");
	}
	uint64_t getUint64() const
	{
		bool b;
		uint64_t v = getUint64(&b);
		if (!b) throw cybozu::Exception("Fp:getUint64:large value");
		return v;
	}
	int64_t getInt64() const
	{
		bool b;
		int64_t v = getInt64(&b);
		if (!b) throw cybozu::Exception("Fp:getInt64:large value");
		return v;
	}
	void getMpz(mpz_class& x) const
	{
		bool b;
		getMpz(&b, x);
		if (!b) throw cybozu::Exception("Fp:getMpz");
	}
	mpz_class getMpz() const
	{
		mpz_class x;
		getMpz(x);
		return x;
	}
#endif
};

#if defined(__GNUC__) && !defined(__ANDROID__)
	// x must be in [200, 65535]. lower values indicate a higher priority.
	#define MCL_INIT_PRIORITY(x) __attribute__((init_priority(x)))
#else
	#define MCL_INIT_PRIORITY(x)
#endif
#ifdef MCL_DLL_IMPORT_STATIC
// op_ refers to the instance in mcl.dll
template<int tag, size_t maxBitSize>
fp::Op& FpT<tag, maxBitSize>::op_ = *fp::getOpPtr(tag, maxBitSize);
#elif defined(_MSC_VER) && !defined(MCL_DLL_EXPORT)
// op_ is defined only in the library (src/fp.cpp, src/msm_avx.cpp)
#else
// Declare op_ as an external variable
template<int tag, size_t maxBitSize>
fp::Op FpT<tag, maxBitSize>::op_;
#endif

} // mcl

#ifndef CYBOZU_DONT_USE_EXCEPTION
#ifdef CYBOZU_USE_BOOST
namespace mcl {

template<int tag, size_t maxBitSize>
size_t hash_value(const mcl::FpT<tag, maxBitSize>& x, size_t v = 0)
{
	return static_cast<size_t>(cybozu::hash64(x.getUnit(), x.getUnitSize(), v));
}

}
#else
namespace std { CYBOZU_NAMESPACE_TR1_BEGIN

template<int tag, size_t maxBitSize>
struct hash<mcl::FpT<tag, maxBitSize> > {
	size_t operator()(const mcl::FpT<tag, maxBitSize>& x, uint64_t v = 0) const
	{
		return static_cast<size_t>(cybozu::hash64(x.getUnit(), x.getUnitSize(), v));
	}
};

CYBOZU_NAMESPACE_TR1_END } // std::tr1
#endif
#endif

#ifdef _MSC_VER
	#pragma warning(pop)
#endif
