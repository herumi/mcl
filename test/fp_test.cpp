#define PUT(x) std::cout << #x "=" << (x) << std::endl
#define CYBOZU_TEST_DISABLE_AUTO_RUN
#include <cybozu/test.hpp>
#include <mcl/fp_def.hpp>
#include "../src/low_func.hpp"
#include "../src/llvm_proto.hpp"
#include "../src/prime_tbl.hpp"
#include <time.h>
#include <math.h>
#include <cybozu/benchmark.hpp>
#include <cybozu/sha2.hpp>
#include <cybozu/xorshift.hpp>

#ifdef _MSC_VER
	#pragma warning(disable: 4127) // const condition
#endif

using namespace mcl;
using namespace mcl::fp;

// the p and the r of the curve fixed by MCL_USE_GRUMPKIN
#if MCL_USE_GRUMPKIN == 1
static const char *g_fixed_p = "0x30644e72e131a029b85045b68181585d97816a916871ca8d3c208c16d87cfd47";
static const char *g_fixed_r = "0x30644e72e131a029b85045b68181585d2833e84879b9709143e1f593f0000001";
#elif MCL_USE_GRUMPKIN == 2
static const char *g_fixed_p = "0x240026400f3d82b2e42de125b00158405b710818ac00000840046200950400000000001380052e000000000000000013";
static const char *g_fixed_r = "0x240026400f3d82b2e42de125b00158405b710818ac000007e0042f008e3e00000000001080046200000000000000000d";
#endif

CYBOZU_TEST_AUTO(sizeof)
{
	CYBOZU_TEST_EQUAL(sizeof(Fp), sizeof(mcl::Unit) * Fp::maxSize);
}

void cstrTest()
{
	const struct {
		const char *str;
		int val;
	} tbl[] = {
		{ "0", 0 },
		{ "1", 1 },
		{ "123", 123 },
		{ "0x123", 0x123 },
		{ "0b10101", 21 },
	};
	for (size_t i = 0; i < CYBOZU_NUM_OF_ARRAY(tbl); i++) {
		// string cstr
		Fp x(tbl[i].str);
		CYBOZU_TEST_EQUAL(x, tbl[i].val);

		// int cstr
		Fp y(tbl[i].val);
		CYBOZU_TEST_EQUAL(y, x);

		// copy cstr
		Fp z(x);
		CYBOZU_TEST_EQUAL(z, x);

		// assign int
		Fp w;
		w = tbl[i].val;
		CYBOZU_TEST_EQUAL(w, x);

		// assign self
		Fp u;
		u = w;
		CYBOZU_TEST_EQUAL(u, x);

		// conv
		std::ostringstream os;
		os << tbl[i].val;

		std::string str;
		x.getStr(str);
		CYBOZU_TEST_EQUAL(str, os.str());
	}
	const struct {
		const char *str;
		int val;
	} tbl2[] = {
		{ "-123", 123 },
		{ "-0x123", 0x123 },
		{ "-0b10101", 21 },
	};
	for (size_t i = 0; i < CYBOZU_NUM_OF_ARRAY(tbl2); i++) {
		Fp x(tbl2[i].str);
		x = -x;
		CYBOZU_TEST_EQUAL(x, tbl2[i].val);
	}
}

void setStrTest()
{
	const struct {
		const char *in;
		int out;
		int base;
	} tbl[] = {
		{ "100", 100, 0 }, // set base = 10 if base = 0
		{ "100", 4, 2 },
		{ "100", 256, 16 },
		{ "0b100", 4, 0 },
		{ "0b100", 4, 2 },
		{ "0x100", 256, 0 },
		{ "0x100", 256, 16 },
		{ "0b100", 0xb100, 16 }, // hex string
	};
	for (size_t i = 0; i < CYBOZU_NUM_OF_ARRAY(tbl); i++) {
		Fp x;
		x.setStr(tbl[i].in, tbl[i].base);
		CYBOZU_TEST_EQUAL(x, tbl[i].out);
	}
	// use prefix if base conflicts with prefix
	{
		Fp x;
		CYBOZU_TEST_EXCEPTION(x.setStr("0b100", 10), cybozu::Exception);
		CYBOZU_TEST_EXCEPTION(x.setStr("0x100", 2), cybozu::Exception);
		CYBOZU_TEST_EXCEPTION(x.setStr("0x100", 10), cybozu::Exception);

		x = 1;
		std::string s;
		s.resize(Fp::getOp().N * mcl::UnitBitSize, '0');
		s = "0b" + s;
		x.setStr(s, 2);
		CYBOZU_TEST_ASSERT(x.isZero());
		s += '0';
		CYBOZU_TEST_EXCEPTION(x.setStr(s, 2), cybozu::Exception);
	}
}

void streamTest()
{
	const struct {
		const char *in;
		int out10;
		int out16;
	} tbl[] = {
		{ "100", 100, 256 }, // set base = 10 if base = 0
		{ "0x100", 256, 256 },
		{ "0b100", 4, 0xb100 }, // 0b100 = 0xb100 if std::hex
	};
	Fp::setIoMode(0);
	for (size_t i = 0; i < CYBOZU_NUM_OF_ARRAY(tbl); i++) {
		{
			std::istringstream is(tbl[i].in);
			Fp x;
			is >> x;
			CYBOZU_TEST_EQUAL(x, tbl[i].out10);
		}
		{
			std::istringstream is(tbl[i].in);
			Fp x;
			is >> std::hex >> x;
			CYBOZU_TEST_EQUAL(x, tbl[i].out16);
		}
	}
	{
		std::ostringstream os;
		os << Fp(123);
		CYBOZU_TEST_EQUAL(os.str(), "123");
	}
	{
		std::ostringstream os;
		os << std::hex << Fp(0x123);
		CYBOZU_TEST_EQUAL(os.str(), "123");
	}
	{
		std::ostringstream os;
		os << std::hex << std::showbase << Fp(0x123);
		CYBOZU_TEST_EQUAL(os.str(), "0x123");
	}
}

void ioModeTest()
{
	Fp x(123);
	const struct {
		mcl::IoMode ioMode;
		std::string expected;
	} tbl[] = {
		{ mcl::IoBin, "1111011" },
		{ mcl::IoDec, "123" },
		{ mcl::IoHex, "7b" },
	};
	for (size_t i = 0; i < CYBOZU_NUM_OF_ARRAY(tbl); i++) {
		Fp::setIoMode(tbl[i].ioMode);
		for (int j = 0; j < 2; j++) {
			std::stringstream ss;
			if (j == 1) {
				ss << std::hex;
			}
			ss << x;
			CYBOZU_TEST_EQUAL(ss.str(), tbl[i].expected);
			Fp y;
			y.clear();
			ss >> y;
			CYBOZU_TEST_EQUAL(x, y);
		}
	}
	for (int i = 0; i < 2; i++) {
		if (i == 0) {
			Fp::setIoMode(mcl::IoArray);
		} else {
			Fp::setIoMode(mcl::IoArrayRaw);
		}
		std::stringstream ss;
		ss << x;
		CYBOZU_TEST_EQUAL(ss.str().size(), Fp::getByteSize());
		Fp y;
		ss >> y;
		CYBOZU_TEST_EQUAL(x, y);
	}
	Fp::setIoMode(mcl::IoAuto);
}

void edgeTest()
{
	const mpz_class& m = Fp::getOp().mp;
	/*
		real mont
		   0    0
		   1    R^-1
		   R    1
		  -1    -R^-1
		  -R    -1
	*/
	mpz_class t = 1;
	const size_t N = Fp::getUnitSize();
	const mpz_class R = (t << (N * mcl::UnitBitSize)) % m;
	const mpz_class tbl[] = {
		0, 1, 2, 0x12345678, R, m - R, m-1, m-2, m-3
	};
	for (size_t i = 0; i < CYBOZU_NUM_OF_ARRAY(tbl); i++) {
		const mpz_class& x = tbl[i];
		for (size_t j = i; j < CYBOZU_NUM_OF_ARRAY(tbl); j++) {
			const mpz_class& y = tbl[j];
			mpz_class z = (x * y) % m;
			Fp xx, yy;
			xx.setMpz(x);
			yy.setMpz(y);
			Fp zz = xx * yy;
			zz.getMpz(t);
			CYBOZU_TEST_EQUAL(z, t);
		}
	}
	t = m;
	t /= 2;
	Fp x;
	x.setMpz(t);
	CYBOZU_TEST_EQUAL(x * 2, -1);
	t += 1;
	x.setMpz(t);
	CYBOZU_TEST_EQUAL(x * 2, 1);
}

void convTest()
{
#if 1
	const char *bin, *hex, *dec;
	if (Fp::getBitSize() <= 117) {
		bin = "0b1000000000000000000000000000000000000000000000000000000000001110";
		hex = "0x800000000000000e";
		dec = "9223372036854775822";
	} else {
		bin = "0b100100011010001010110011110001001000000010010001101000101011001111000100100000001001000110100010101100111100010010000";
		hex = "0x123456789012345678901234567890";
		dec = "94522879687365475552814062743484560";
	}
#else
	const char *bin = "0b1001000110100";
	const char *hex = "0x1234";
	const char *dec = "4660";
#endif
	Fp b(bin);
	Fp h(hex);
	Fp d(dec);
	CYBOZU_TEST_EQUAL(b, h);
	CYBOZU_TEST_EQUAL(b, d);

	std::string str;
	b.getStr(str, mcl::IoBinPrefix);
	CYBOZU_TEST_EQUAL(str, bin);
	b.getStr(str);
	CYBOZU_TEST_EQUAL(str, dec);
	b.getStr(str, mcl::IoHexPrefix);
	CYBOZU_TEST_EQUAL(str, hex);
}

void compareTest()
{
	{
		const struct {
			int lhs;
			int rhs;
			int cmp;
		} tbl[] = {
			{ 0, 0, 0 },
			{ 1, 0, 1 },
			{ 0, 1, -1 },
			{ -1, 0, 1 }, // m-1, 0
			{ 0, -1, -1 }, // 0, m-1
			{ 123, 456, -1 },
			{ 456, 123, 1 },
		};
		for (size_t i = 0; i < CYBOZU_NUM_OF_ARRAY(tbl); i++) {
			const Fp x(tbl[i].lhs);
			const Fp y(tbl[i].rhs);
			const int cmp = tbl[i].cmp;
			if (cmp == 0) {
				CYBOZU_TEST_EQUAL(x, y);
				CYBOZU_TEST_ASSERT(x >= y);
				CYBOZU_TEST_ASSERT(x <= y);
			} else if (cmp > 0) {
				CYBOZU_TEST_ASSERT(x > y);
				CYBOZU_TEST_ASSERT(x >= y);
			} else {
				CYBOZU_TEST_ASSERT(x < y);
				CYBOZU_TEST_ASSERT(x <= y);
			}
		}
	}
	{
		Fp x(5);
		CYBOZU_TEST_ASSERT(x < 10);
		CYBOZU_TEST_ASSERT(x == 5);
		CYBOZU_TEST_ASSERT(x > 2);
	}
	{
		Fp x(1);
		CYBOZU_TEST_ASSERT(x.isOne());
		x = 2;
		CYBOZU_TEST_ASSERT(!x.isOne());
	}
	{
		const struct {
			int v;
			bool expected;
		} tbl[] = {
			{ 0, false },
			{ 1, false },
			{ -1, true },
		};
		for (size_t i = 0; i < CYBOZU_NUM_OF_ARRAY(tbl); i++) {
			Fp x = tbl[i].v;
			CYBOZU_TEST_EQUAL(x.isNegative(), tbl[i].expected);
		}
		std::string str;
		Fp::getModulo(str);
		char buf[1024];
		size_t n = Fp::getModulo(buf, sizeof(buf));
		CYBOZU_TEST_EQUAL(n, str.size());
		CYBOZU_TEST_EQUAL(buf, str.c_str());
		mpz_class half(str);
		half = (half - 1) / 2;
		Fp x;
		x.setMpz(half - 1);
		CYBOZU_TEST_ASSERT(!x.isNegative());
		x.setMpz(half);
		CYBOZU_TEST_ASSERT(!x.isNegative());
		x.setMpz(half + 1);
		CYBOZU_TEST_ASSERT(x.isNegative());
	}
}

void moduloTest(const char *pStr)
{
	std::string str;
	Fp::getModulo(str);
	CYBOZU_TEST_EQUAL(str, mcl::gmp::getStr(mpz_class(pStr)));
}

void opeTest()
{
	const struct {
		int x;
		int y;
		int add; // x + y
		int sub; // x - y
		int mul; // x * y
		int sqr; // x^2
	} tbl[] = {
		{ 0, 1, 1, -1, 0, 0 },
		{ 9, 5, 14, 4, 45, 81 },
		{ 10, 13, 23,  -3, 130, 100 },
		{ 2000, 1000, 3000, 1000, 2000 * 1000, 2000 * 2000 },
		{ 12345, 9999, 12345 + 9999, 12345 - 9999, 12345 * 9999, 12345 * 12345 },
	};
	for (size_t i = 0; i < CYBOZU_NUM_OF_ARRAY(tbl); i++) {
		const Fp x(tbl[i].x);
		const Fp y(tbl[i].y);
		Fp z;
		Fp::add(z, x, y);
		CYBOZU_TEST_EQUAL(z, tbl[i].add);
		Fp::sub(z, x, y);
		CYBOZU_TEST_EQUAL(z, tbl[i].sub);
		Fp::mul(z, x, y);
		CYBOZU_TEST_EQUAL(z, tbl[i].mul);

		Fp r;
		Fp::inv(r, y);
		Fp::mul(z, z, r);
		CYBOZU_TEST_EQUAL(z, tbl[i].x);
		z = x + y;
		CYBOZU_TEST_EQUAL(z, tbl[i].add);
		z = x - y;
		CYBOZU_TEST_EQUAL(z, tbl[i].sub);
		z = x * y;
		CYBOZU_TEST_EQUAL(z, tbl[i].mul);

		Fp::sqr(z, x);
		CYBOZU_TEST_EQUAL(z, tbl[i].sqr);

		z = x / y;
		z *= y;
		CYBOZU_TEST_EQUAL(z, tbl[i].x);
	}
	if (!Fp::isFullBit()) {
		Fp x(5), y(3), z;
		Fp::addPre(z, x, y);
		if (Fp::compareRaw(z, Fp::getP()) >= 0) {
			Fp::subPre(z, z, Fp::getP());
		}
		CYBOZU_TEST_EQUAL(z, Fp(8));
		if (Fp::compareRaw(x, y) < 0) {
			Fp::addPre(x, x, Fp::getP());
		}
		Fp::subPre(x, x, y);
		CYBOZU_TEST_EQUAL(x, Fp(2));
	}
}

struct tag2;

void powTest()
{
	Fp x, y, z;
	x = 12345;
	z = 1;
	for (int i = 0; i < 100; i++) {
		Fp::pow(y, x, i);
		CYBOZU_TEST_EQUAL(y, z);
		z *= x;
	}
	x = z;
	Fp::pow(z, x, Fp::getOp().mp - 1);
	CYBOZU_TEST_EQUAL(z, 1);
	Fp::pow(z, x, Fp::getOp().mp);
	CYBOZU_TEST_EQUAL(z, x);
}

// compare pow with the binary method for large exponents
void powLargeTest()
{
	const size_t bitN = Fp::getOp().bitSize;
	cybozu::XorShift rg;
	for (int i = 0; i < 200; i++) {
		mpz_class e;
		if (i < 50) {
			// a long run of zeros in the middle
			e = (mpz_class(1) << (bitN - 1 - i)) + i;
		} else if (i < 100) {
			// trailing zeros
			e = mpz_class(i * 2 + 1) << (i - 50);
		} else {
			mcl::gmp::getRand(e, 2 + (i * 7) % (bitN - 1), rg);
		}
		Fp x, y, z;
		x.setByCSPRNG(rg);
		y = 1;
		for (size_t j = mcl::gmp::getBitSize(e); j > 0; j--) {
			Fp::sqr(y, y);
			if (mcl::gmp::testBit(e, j - 1)) y *= x;
		}
		Fp::pow(z, x, e);
		CYBOZU_TEST_EQUAL(z, y);
		Fp::pow(x, x, e); // the same variable
		CYBOZU_TEST_EQUAL(x, y);
	}
}

void mulUnitTest()
{
	Fp x(-1), y, z;
	for (unsigned int u = 0; u < 20; u++) {
		Fp::mul(y, x, u);
		Fp::mulUnit(z, x, u);
		CYBOZU_TEST_EQUAL(y, z);
	}
}

void powNegTest()
{
	Fp x, y, z;
	x = 12345;
	z = 1;
	Fp rx = 1 / x;
	for (int i = 0; i < 100; i++) {
		Fp::pow(y, x, -i);
		CYBOZU_TEST_EQUAL(y, z);
		z *= rx;
	}
}

void powFpTest()
{
	Fp x, y, z;
	x = 12345;
	z = 1;
	for (int i = 0; i < 100; i++) {
		Fp::pow(y, x, Fp(i));
		CYBOZU_TEST_EQUAL(y, z);
		z *= x;
	}
}

void powGmp()
{
	Fp x, y, z;
	x = 12345;
	z = 1;
	for (int i = 0; i < 100; i++) {
		Fp::pow(y, x, mpz_class(i));
		CYBOZU_TEST_EQUAL(y, z);
		z *= x;
	}
}

void setArrayTest1()
{
	uint8_t b1[] = { 0x56, 0x34, 0x12 };
	Fp x;
	x.setArray(b1, 3);
	CYBOZU_TEST_EQUAL(x, 0x123456);
	uint32_t b2[] = { 0x12, 0x34 };
	x.setArray(b2, 2);
	CYBOZU_TEST_EQUAL(x, Fp("0x3400000012"));
}

void setArrayMaskTest1()
{
	uint8_t b1[] = { 0x56, 0x34, 0x12 };
	Fp x;
	x.setArrayMask(b1, 3);
	CYBOZU_TEST_EQUAL(x, 0x123456);
	uint32_t b2[] = { 0x12, 0x34 };
	x.setArrayMask(b2, 2);
	CYBOZU_TEST_EQUAL(x, Fp("0x3400000012"));
}

void setArrayModTest()
{
	const mpz_class& p = Fp::getOp().mp;
	mpz_class tbl[] = {
		0, // max
		0,
		1,
		p - 1,
		p,
		p + 1,
		p * 2 - 1,
		p * 2,
		p * 2 + 1,
		p * (p - 1) - 1,
		p * (p - 1),
		p * (p - 1) + 1,
		p * p - 1,
		p * p,
		p * p + 1,
	};
	std::string maxStr(mcl::gmp::getBitSize(p) * 2, '1');
	mcl::gmp::setStr(tbl[0], maxStr, 2);
	const size_t unitByteSize = sizeof(mcl::Unit);
	for (size_t i = 0; i < CYBOZU_NUM_OF_ARRAY(tbl); i++) {
		const mpz_class& x = tbl[i];
		const mcl::Unit *px = mcl::gmp::getUnit(x);
		const size_t xn = mcl::gmp::getUnitSize(x);
		const size_t xByteSize = xn * unitByteSize;
		Fp y;
		bool b;
		y.setArrayMod(&b, px, xn);
		bool expected = xByteSize <= MCL_MAX_BUF_BYTE_SIZE;
		CYBOZU_TEST_EQUAL(b, expected);
		if (!b) continue;
		CYBOZU_TEST_EQUAL(y.getMpz(), x % p);
	}
}

struct RecordRg {
	cybozu::XorShift rg;
	uint8_t buf[128];
	uint32_t n;
	RecordRg() : n(0) {}
	static uint32_t read(void *self, void *out, uint32_t byteSize)
	{
		RecordRg& r = *static_cast<RecordRg*>(self);
		if (byteSize > sizeof(r.buf)) return 0;
		r.rg.read(r.buf, byteSize);
		memcpy(out, r.buf, byteSize);
		r.n = byteSize;
		return byteSize;
	}
};

/*
	setByCSPRNG reads (bitSize + 128) bits and reduces them mod p.
	The old one (setArrayMask) took the values of H = [p - 2^(bitSize-1), 2^(bitSize-1)) twice as often as the others.
*/
void setByCSPRNGTest()
{
	const mpz_class& p = Fp::getOp().mp;
	const size_t bitSize = Fp::getBitSize();
	const size_t byteSize = (bitSize + 128 + 7) / 8;
	const mpz_class half = mpz_class(1) << (bitSize - 1);
	const mpz_class lo = p - half;
	// q = Pr[x in H] for the uniform x = (2^bitSize - p) / p
	const mpz_class q30 = ((half - lo) << 30) / p;
	const double q = double(mcl::gmp::getUnit(q30, 0)) / double(1 << 30);
	const int N = 20000;
	RecordRg rec;
	mcl::fp::RandGen rg(&rec, RecordRg::read);
	int c = 0;
	for (int i = 0; i < N; i++) {
		Fp x;
		bool b;
		x.setByCSPRNG(&b, rg);
		CYBOZU_TEST_ASSERT(b);
		mpz_class v = x.getMpz();
		if (i < 100) {
			CYBOZU_TEST_EQUAL(rec.n, byteSize);
			mpz_class t = 0;
			for (size_t j = 0; j < rec.n; j++) {
				t = (t << 8) + rec.buf[rec.n - 1 - j];
			}
			CYBOZU_TEST_EQUAL(v, t % p);
		}
		if (v >= lo && v < half) c++;
	}
	const double sigma = sqrt(N * q * (1 - q));
	CYBOZU_TEST_ASSERT(fabs(c - N * q) <= 5 * sigma + 1);
}

CYBOZU_TEST_AUTO(set64bit)
{
#if MCL_USE_GRUMPKIN != 0
	Fp::init(g_fixed_p);
#else
	Fp::init("3138550867693340381917894711603833208051177722232017256453");
#endif
	const struct {
		const char *p;
		int64_t i;
	} tbl[] = {
		{ "0x1234567812345678", int64_t(0x1234567812345678ull) },
		{ "-5", -5 },
	};
	for (size_t i = 0; i < CYBOZU_NUM_OF_ARRAY(tbl); i++) {
		Fp x(tbl[i].p);
		Fp y(tbl[i].i);
		CYBOZU_TEST_EQUAL(x, y);
	}
}

void getUint64Test()
{
	const uint64_t tbl[] = {
		0, 1, 123, 0xffffffff, int64_t(0x7fffffffffffffffull)
	};
	for (size_t i = 0; i < CYBOZU_NUM_OF_ARRAY(tbl); i++) {
		uint64_t a = tbl[i];
		Fp x(a);
		uint64_t b = x.getUint64();
		CYBOZU_TEST_ASSERT(!x.isNegative());
		CYBOZU_TEST_EQUAL(a, b);
	}
	{
		Fp x("0xffffffffffffffff");
		CYBOZU_TEST_EQUAL(x.getUint64(), uint64_t(0xffffffffffffffffull));
	}
	{
		Fp x("0x10000000000000000");
		CYBOZU_TEST_EXCEPTION(x.getUint64(), cybozu::Exception);
		x = -1;
		CYBOZU_TEST_EXCEPTION(x.getUint64(), cybozu::Exception);
	}
	{
		Fp x("0x10000000000000000");
		bool b = true;
		CYBOZU_TEST_EQUAL(x.getUint64(&b), 0u);
		CYBOZU_TEST_ASSERT(!b);
	}
}

void getInt64Test()
{
	const int64_t tbl[] = {
		0, 1, 123, 0xffffffff, int64_t(0x7fffffffffffffffull),
		-1, -2, -12345678, -int64_t(0x7fffffffffffffffull) - 1/*-int64_t(1) << 63*/,
	};
	for (size_t i = 0; i < CYBOZU_NUM_OF_ARRAY(tbl); i++) {
		int64_t a = tbl[i];
		Fp x(a);
		CYBOZU_TEST_EQUAL(x.isNegative(), a < 0);
		int64_t b = x.getInt64();
		CYBOZU_TEST_EQUAL(a, b);
	}
	{
		Fp x("0x8000000000000000");
		CYBOZU_TEST_EXCEPTION(x.getInt64(), cybozu::Exception);
	}
	{
		Fp x("0x8000000000000000");
		bool b = true;
		CYBOZU_TEST_EQUAL(x.getInt64(&b), 0u);
		CYBOZU_TEST_ASSERT(!b);
	}
}

void getLittleEndianTest()
{
	if (Fp::getOp().bitSize < 80) return;
	const struct {
		const char *in;
		uint8_t out[16];
		size_t size;
	} tbl[] = {
		{ "0", { 0 }, 1 },
		{ "1", { 1 }, 1 },
		{ "0x1200", { 0x00, 0x12 }, 2 },
		{ "0x123400", { 0x00, 0x34, 0x12 }, 3 },
		{ "0x1234567890123456ab", { 0xab, 0x56, 0x34, 0x12, 0x90, 0x78, 0x56, 0x34, 0x12 }, 9 },
	};
	for (size_t i = 0; i < CYBOZU_NUM_OF_ARRAY(tbl); i++) {
		Fp x(tbl[i].in);
		uint8_t buf[128];
		size_t n = x.getLittleEndian(buf, tbl[i].size);
		CYBOZU_TEST_EQUAL(n, tbl[i].size);
		CYBOZU_TEST_EQUAL_ARRAY(buf, tbl[i].out, n);

		n = x.getLittleEndian(buf, tbl[i].size + 1);
		CYBOZU_TEST_EQUAL(n, tbl[i].size);
		CYBOZU_TEST_EQUAL_ARRAY(buf, tbl[i].out, n);

		n = x.getLittleEndian(buf, tbl[i].size - 1);
		CYBOZU_TEST_EQUAL(n, 0);
	}
}

void divBy2Test()
{
	const int tbl[] = { -4, -3, -2, -1, 0, 1, 2, 3 };
	for (size_t i = 0; i < CYBOZU_NUM_OF_ARRAY(tbl); i++) {
		Fp x(tbl[i]), y;
		Fp::divBy2(y, x);
		y *= 2;
		CYBOZU_TEST_EQUAL(y, x);
		y = x;
		Fp::divBy2(y, y);
		y *= 2;
		CYBOZU_TEST_EQUAL(y, x);
	}
}

void getStrTest()
{
	Fp x(0);
	std::string str;
	str = x.getStr();
	CYBOZU_TEST_EQUAL(str, "0");
	str = x.getStr(mcl::IoBinPrefix);
	CYBOZU_TEST_EQUAL(str, "0b0");
	str = x.getStr(mcl::IoBin);
	CYBOZU_TEST_EQUAL(str, "0");
	str = x.getStr(mcl::IoHexPrefix);
	CYBOZU_TEST_EQUAL(str, "0x0");
	str = x.getStr(mcl::IoHex);
	CYBOZU_TEST_EQUAL(str, "0");

	x = 123;
	str = x.getStr();
	CYBOZU_TEST_EQUAL(str, "123");
	str = x.getStr(mcl::IoBinPrefix);
	CYBOZU_TEST_EQUAL(str, "0b1111011");
	str = x.getStr(mcl::IoBin);
	CYBOZU_TEST_EQUAL(str, "1111011");
	str = x.getStr(mcl::IoHexPrefix);
	CYBOZU_TEST_EQUAL(str, "0x7b");
	str = x.getStr(mcl::IoHex);
	CYBOZU_TEST_EQUAL(str, "7b");

	{
		std::ostringstream os;
		os << x;
		CYBOZU_TEST_EQUAL(os.str(), "123");
	}
	{
		std::ostringstream os;
		os << std::hex << std::showbase << x;
		CYBOZU_TEST_EQUAL(os.str(), "0x7b");
	}
	{
		std::ostringstream os;
		os << std::hex << x;
		CYBOZU_TEST_EQUAL(os.str(), "7b");
	}
	const char *tbl[] = {
		"0x0",
		"0x5",
		"0x123",
		"0x123456789012345679adbc",
		"0xffffffff26f2fc170f69466a74defd8d",
		"0x100000000000000000000000000000033",
		"0x11ee12312312940000000000000000000000000002342343"
	};
	for (size_t i = 0; i < CYBOZU_NUM_OF_ARRAY(tbl); i++) {
		const char *s = tbl[i];
		mpz_class mx(s);
		if (mx >= Fp::getOp().mp) continue;
		Fp y(s);
		std::string xs, ys;
		mcl::gmp::getStr(xs, mx, 16);
		y.getStr(ys, 16);
		CYBOZU_TEST_EQUAL(xs, ys);
	}
}

void setHashOfTest()
{
	const char msgTbl[][64] = {
		"", "abc", "111111111111111111111111111111111111",
	};
	for (size_t i = 0; i < CYBOZU_NUM_OF_ARRAY(msgTbl); i++) {
		size_t bitSize = Fp::getBitSize();
		const char *msg = msgTbl[i];
		size_t msgSize = strlen(msg);
		std::string digest;
		if (bitSize <= 256) {
			digest.resize(256/8);
			cybozu::Sha256().digest(&digest[0], digest.size(), msg, msgSize);
		} else {
			digest.resize(512/8);
			cybozu::Sha512().digest(&digest[0], digest.size(), msg, msgSize);
		}
		Fp x, y;
		x.setArrayMask((const uint8_t*)digest.data(), digest.size());
		y.setHashOf(msgTbl[i]);
		CYBOZU_TEST_EQUAL(x, y);
	}
}

CYBOZU_TEST_AUTO(getArray)
{
	const struct {
		const char *s;
		uint32_t v[4];
		size_t vn;
	} tbl[] = {
		{ "0", { 0, 0, 0, 0 }, 1 },
		{ "1234", { 1234, 0, 0, 0 }, 1 },
		{ "0xaabbccdd12345678", { 0x12345678, 0xaabbccdd, 0, 0 }, 2 },
		{ "0x11112222333344445555666677778888", { 0x77778888, 0x55556666, 0x33334444, 0x11112222 }, 4 },
	};
	for (size_t i = 0; i < CYBOZU_NUM_OF_ARRAY(tbl); i++) {
		mpz_class x(tbl[i].s);
		const size_t bufN = 8;
		uint32_t buf[bufN];
		mcl::gmp::getArray(buf, bufN, x);
		size_t n = mcl::bint::getRealSize(buf, bufN);
		CYBOZU_TEST_EQUAL(n, tbl[i].vn);
		CYBOZU_TEST_EQUAL_ARRAY(buf, tbl[i].v, n);
	}
}

void serializeTest()
{
	const char *tbl[] = { "0", "-1", "123" };
	for (size_t i = 0; i < CYBOZU_NUM_OF_ARRAY(tbl); i++) {
		char buf[1024];
		Fp x, y;
		x.setStr(tbl[i]);
		size_t n = x.serialize(buf, sizeof(buf));
		CYBOZU_TEST_EQUAL(n, Fp::getByteSize());
		y.deserialize(buf, n);
		CYBOZU_TEST_EQUAL(x, y);

		n = x.serialize(buf, sizeof(buf), mcl::IoSerializeHexStr);
		CYBOZU_TEST_EQUAL(n, Fp::getByteSize() * 2);
		y.deserialize(buf, n, mcl::IoSerializeHexStr);
		CYBOZU_TEST_EQUAL(x, y);
	}
	{
		Fp x;
		x.setStr("0x112233445566778899");
		const uint8_t expected[] = { 0x99, 0x88, 0x77, 0x66, 0x55, 0x44, 0x33, 0x22, 0x11 };
		uint8_t buf[128];
		{
			// little endian
			size_t n = x.serialize(buf, sizeof(buf), mcl::IoArray);
			CYBOZU_TEST_EQUAL(n, Fp::getByteSize());
			for (size_t i = 0; i < sizeof(expected); i++) {
				CYBOZU_TEST_EQUAL(buf[i], expected[i]);
			}
			for (size_t i = sizeof(expected); i < n; i++) {
				CYBOZU_TEST_EQUAL(buf[i], 0);
			}
		}
		// big endian
		{
			size_t n = x.serialize(buf, sizeof(buf), mcl::IoArray | mcl::IoBigEndian);
			CYBOZU_TEST_EQUAL(n, Fp::getByteSize());
			for (size_t i = 0; i < n - sizeof(expected); i++) {
				CYBOZU_TEST_EQUAL(buf[i], 0);
			}
			for (size_t i = 0; i < sizeof(expected); i++) {
				CYBOZU_TEST_EQUAL(buf[n - 1 - i], expected[i]);
			}
		}
	}
}

void modpTest()
{
	const mpz_class& p = Fp::getOp().mp;
	mpz_class tbl[] = {
		0, // max
		0,
		1,
		p - 1,
		p,
		p + 1,
		p * 2 - 1,
		p * 2,
		p * 2 + 1,
		p * (p - 1) - 1,
		p * (p - 1),
		p * (p - 1) + 1,
		p * p - 1,
		p * p,
		p * p + 1,
	};
	std::string maxStr(mcl::gmp::getBitSize(p) * 2, '1');
	mcl::gmp::setStr(tbl[0], maxStr, 2);
	mcl::Modp modp;
	const bool ok = modp.init(p);
	if (!ok) {
		std::cout << "modp.init fail for p=" << p << std::endl;
	}
	for (size_t i = 0; i < CYBOZU_NUM_OF_ARRAY(tbl); i++) {
		const mpz_class& x = tbl[i];
		mcl::Unit y[mcl::maxUnitSize];
		const bool b = modp.modp(y, mcl::gmp::getUnit(x), mcl::gmp::getUnitSize(x));
		CYBOZU_TEST_EQUAL(b, ok);
		if (!b) continue;
		mpz_class r1, r2;
		r1 = x % p;
		bool b2;
		mcl::gmp::setArray(&b2, r2, y, modp.N);
		CYBOZU_TEST_ASSERT(b2);
		CYBOZU_TEST_EQUAL(r1, r2);
	}
}

#include <iostream>
#if (defined(MCL_USE_LLVM) || defined(MCL_X64_ASM)) && (MCL_FP_BIT >= 521)
CYBOZU_TEST_AUTO(mod_NIST_P521)
{
	const size_t len = 521;
	const size_t N = len / mcl::UnitBitSize;
	const char *tbl[] = {
		"0",
		"0xffffffff",
		"0x1fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff0",
		"0x1fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffe",
		"0x1ffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff",
		"0x20000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000",
		"0x20000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000001",
		"0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff00111423424",
		"0x11111111111111112222222222222222333333333333333344444444444444445555555555555555666666666666666677777777777777778888888888888888aaaaaaaaaaaaaaaabbbbbbbbbbbbbbbbccccccccccccccccddddddddddddddddeeeeeeeeeeeeeeeeffffffffffffffff1234712341234123412341234123412341234",
		"0x3ffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff",
	};
	const char *p = "0x1ffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff";
	Fp::init(p);
	const mpz_class mp(p);
	for (size_t i = 0; i < CYBOZU_NUM_OF_ARRAY(tbl); i++) {
		mpz_class mx(tbl[i]);
		mcl::Unit in[N * 2 + 1] = {};
		mcl::Unit ok[N + 1];
		mcl::Unit ex[N + 1];
		mcl::gmp::getArray(in, N * 2 + 1, mx);
		mpz_class my = mx % mp;
		mcl::gmp::getArray(ok, N + 1, my);
#ifdef MCL_USE_LLVM
		mcl_fpDbl_mod_NIST_P521L(ex, in, Fp::getOp().p);
		CYBOZU_TEST_EQUAL_ARRAY(ex, ok, N + 1);
#endif
#ifdef MCL_X64_ASM
		const mcl::fp::Op& op = Fp::getOp();
		if (!op.isMont) {
			op.fpDbl_mod(ex, in, op.p);
			CYBOZU_TEST_EQUAL_ARRAY(ex, ok, N + 1);
		}
#endif
	}
}
#endif

void mul2Test()
{
	const int x0 = 1234567;
	Fp x = x0;
	mpz_class mx = x0;
	for (size_t i = 0; i < 100; i++) {
		Fp::mul2(x, x);
		mx = (mx * 2) % Fp::getOp().mp;
		CYBOZU_TEST_EQUAL(mx, x.getMpz());
	}
}

void sqrLoopTest()
{
	const int nTbl[] = { 1, 2, 3, 5, 13, 64, 200 };
	Fp x, y, z;
	for (int i = 0; i < 100; i++) {
		switch (i) {
		case 0: x = 0; break;
		case 1: x = 1; break;
		case 2: x = -1; break;
		default: x.setHashOf(&i, sizeof(i)); break;
		}
		for (size_t j = 0; j < CYBOZU_NUM_OF_ARRAY(nTbl); j++) {
			const int n = nTbl[j];
			y = x;
			for (int k = 0; k < n; k++) {
				Fp::sqr(y, y);
			}
			Fp::sqrLoop(z, x, n);
			CYBOZU_TEST_EQUAL(z, y);
			z = x;
			Fp::sqrLoop(z, z, n);
			CYBOZU_TEST_EQUAL(z, y);
		}
	}
}

void invVecTest()
{
	const size_t maxN = 10;
	Fp x[maxN], y[maxN];
	cybozu::XorShift rg;
	for (size_t n = 0; n < maxN; n++) {
		for (int j = 0; j < 10; j++) {
			size_t retN = 0;
			for (size_t i = 0; i < n; i++) {
				if ((j != 0 && (rg.get32() % 3) == 0) || j == 1) {
					x[i] = i % 2; // 0 or 1
				} else {
					x[i].setByCSPRNG(rg);
					retN++;
				}
				y[i] = 1;
			}
			size_t ret = invVec(y, x, n);
			CYBOZU_TEST_EQUAL(ret, retN);
			for (size_t i = 0; i < n; i++) {
				if (x[i].isZero()) {
					CYBOZU_TEST_ASSERT(y[i].isZero());
				} else {
					CYBOZU_TEST_EQUAL(y[i], 1 / x[i]);
				}
			}
			invVec(x, x, n); // same addr
			CYBOZU_TEST_EQUAL_ARRAY(y, x, n);
		}
	}
}

void innerProductTest()
{
	const size_t maxN = 300;
	Fp x[maxN], y[maxN];
	cybozu::XorShift rg;
	Fp m1 = -1;
	for (int mode = 0; mode < 3; mode++) {
		for (size_t i = 0; i < maxN; i++) {
			switch (mode) {
			case 0: // random
				x[i].setByCSPRNG(rg);
				y[i].setByCSPRNG(rg);
				break;
			case 1: // p - 1
				x[i] = m1;
				y[i] = m1;
				break;
			default: // 0, 1, -1 and random
				x[i] = (i % 3) == 0 ? Fp(0) : (i % 3) == 1 ? Fp(1) : m1;
				y[i].setByCSPRNG(rg);
				break;
			}
		}
		const size_t nTbl[] = { 0, 1, 2, 3, 4, 5, 7, 8, 9, 11, 12, 13, 15, 16, 17, 31, 32, 33, 100, maxN };
		for (size_t j = 0; j < CYBOZU_NUM_OF_ARRAY(nTbl); j++) {
			const size_t n = nTbl[j];
			Fp ok = 0;
			for (size_t i = 0; i < n; i++) {
				ok += x[i] * y[i];
			}
			Fp z = 123;
			Fp::innerProduct(z, x, y, n);
			CYBOZU_TEST_EQUAL(z, ok);
			// x = y
			ok = 0;
			for (size_t i = 0; i < n; i++) {
				ok += x[i] * x[i];
			}
			Fp::innerProduct(z, x, x, n);
			CYBOZU_TEST_EQUAL(z, ok);
		}
	}
	// z is an element of xVec
	{
		Fp ok = 0;
		for (size_t i = 0; i < maxN; i++) {
			ok += x[i] * y[i];
		}
		Fp save = x[3];
		Fp::innerProduct(x[3], x, y, maxN);
		CYBOZU_TEST_EQUAL(x[3], ok);
		x[3] = save;
	}
	Fp z;
	CYBOZU_BENCH_C("innerProduct(300)", 1000, Fp::innerProduct, z, x, y, maxN);
}

// lerp: lerpVec instead of mulAddVec
void mulAddVecTest(bool lerp)
{
	void (*const f)(Fp *, const Fp *, const Fp&, size_t) = lerp ? Fp::lerpVec : Fp::mulAddVec;
	const size_t maxN = 300;
	Fp x[maxN], z[maxN], ok[maxN], w[maxN];
	cybozu::XorShift rg;
	const Fp m1 = -1;
	for (int mode = 0; mode < 4; mode++) {
		Fp y;
		for (size_t i = 0; i < maxN; i++) {
			switch (mode) {
			case 0: // random
				x[i].setByCSPRNG(rg);
				z[i].setByCSPRNG(rg);
				break;
			case 1: // p - 1
				x[i] = m1;
				z[i] = m1;
				break;
			default: // 0, 1, -1 and random
				x[i] = (i % 3) == 0 ? Fp(0) : (i % 3) == 1 ? Fp(1) : m1;
				z[i].setByCSPRNG(rg);
				break;
			}
		}
		switch (mode) {
		case 0: y.setByCSPRNG(rg); break;
		case 1: y = m1; break;
		case 2: y = 0; break;
		default: y = 1; break;
		}
		for (size_t i = 0; i < maxN; i++) {
			ok[i] = z[i] + (lerp ? x[i] - z[i] : x[i]) * y;
		}
		const size_t nTbl[] = { 0, 1, 2, 3, 4, 5, 7, 8, 9, 11, 12, 13, 15, 16, 17, 31, 32, 33, 100, maxN };
		for (size_t j = 0; j < CYBOZU_NUM_OF_ARRAY(nTbl); j++) {
			const size_t n = nTbl[j];
			for (size_t i = 0; i < maxN; i++) w[i] = z[i];
			f(w, x, y, n);
			CYBOZU_TEST_EQUAL_ARRAY(w, ok, n);
			// the elements after n are not changed
			for (size_t i = n; i < maxN; i++) CYBOZU_TEST_EQUAL(w[i], z[i]);
			// z = x
			for (size_t i = 0; i < maxN; i++) w[i] = x[i];
			f(w, w, y, n);
			for (size_t i = 0; i < n; i++) CYBOZU_TEST_EQUAL(w[i], lerp ? x[i] : x[i] * (y + 1));
		}
	}
	// y is an element of zVec or xVec
	for (size_t i = 0; i < maxN; i++) {
		x[i].setByCSPRNG(rg);
		z[i].setByCSPRNG(rg);
	}
	const size_t posTbl[] = { 0, 3, maxN - 1 };
	for (size_t j = 0; j < CYBOZU_NUM_OF_ARRAY(posTbl); j++) {
		const size_t pos = posTbl[j];
		for (size_t i = 0; i < maxN; i++) {
			w[i] = z[i];
			ok[i] = z[i] + (lerp ? x[i] - z[i] : x[i]) * z[pos];
		}
		f(w, x, w[pos], maxN);
		CYBOZU_TEST_EQUAL_ARRAY(w, ok, maxN);
		for (size_t i = 0; i < maxN; i++) {
			w[i] = z[i];
			ok[i] = z[i] + (lerp ? x[i] - z[i] : x[i]) * x[pos];
		}
		f(w, x, x[pos], maxN);
		CYBOZU_TEST_EQUAL_ARRAY(w, ok, maxN);
	}
	const char *const name = lerp ? "lerpVec(300)" : "mulAddVec(300)";
	CYBOZU_BENCH_C(name, 1000, f, z, x, x[0], maxN);
}

void getMontgomeryCoeffTest()
{
	const mcl::fp::Op& op = Fp::getOp();
	const size_t N = op.N;
	Unit *t = (Unit*)CYBOZU_ALLOCA(sizeof(Unit) * (N + 1));
	mcl::bint::mulUnitN(t, op.p, op.rp, N);
	mcl::bint::addUnit(t, N + 1, 1);
	// (p * op.rp + 1) mod (1 << sizeof(Unit)) = 0
	CYBOZU_TEST_EQUAL(t[0], 0u);
}

void getBinWidthTest1(const mpz_class& x, size_t w)
{
	uint8_t bin[512];
	size_t len = mcl::fp::getBinWidth(bin, sizeof(bin), mcl::gmp::getUnit(x), mcl::gmp::getUnitSize(x), w);
	CYBOZU_TEST_ASSERT(len > 0);
	mpz_class y = 0;
	for (size_t i = 0; i < len; i++) {
		y <<= 1;
		uint8_t b = bin[len-1-i];
		CYBOZU_TEST_ASSERT(b < (1<<w));
		CYBOZU_TEST_ASSERT(b == 0 || (b & 1) == 1);
		y += b;
	}
	CYBOZU_TEST_EQUAL(x, y);
}

CYBOZU_TEST_AUTO(getBinWidth)
{
	for (int i = 0; i < 100; i++) {
		getBinWidthTest1(mpz_class(i), 4);
	}
	cybozu::XorShift rg;
	mpz_class x;
	for (int i = 0; i < 100; i++) {
		mcl::gmp::getRand(x, 255, rg);
		size_t w = (rg.get32() & 3) + 3;
		getBinWidthTest1(x, w);
	}
}

void mainTest()
{
	printf("MCL_FP_BIT=%d\n", MCL_FP_BIT);
	const char *tbl[] = {
#if MCL_USE_GRUMPKIN != 0
		g_fixed_p,
		g_fixed_r,
#else
		// N = 3
		"0x30000000000000000000000000000000000000000000002b",
		"0x70000000000000000000000000000000000000000000001f",
		"0x800000000000000000000000000000000000000000000005",
		"0xfffffffffffffffffffffffffffffffffffffffeffffee37",
		"0xfffffffffffffffffffffffe26f2fc170f69466a74defd8d",
		"0xffffffffffffffffffffffffffffffffffffffffffffff13", // max prime

		// N = 4
		"0x0000000000000001000000000000000000000000000000000000000000000085", // min prime
		"0x2523648240000001ba344d80000000086121000000000013a700000000000013",
		"0x7523648240000001ba344d80000000086121000000000013a700000000000017",
		"0x800000000000000000000000000000000000000000000000000000000000005f",
		"0xfffffffffffffffffffffffffffffffffffffffffffffffffffffffefffffc2f", // secp256k1
		"0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff43", // max prime
#if MCL_FP_BIT >= 384

		// N = 6
		"0xfffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffeffffffff0000000000000000ffffffff",
#endif
#if MCL_FP_BIT >= 512

		// N = 8
		"0x65b48e8f740f89bffc8ab0d15e3e4c4ab42d083aedc88c425afbfcc69322c9cda7aac6c567f35507516730cc1f0b4f25c2721bf457aca8351b81b90533c6c87b",
#endif

#if MCL_FP_BIT >= 521
		// N = 9
		"0x1ffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff",
#endif
#endif // MCL_USE_GRUMPKIN
	};
	for (size_t i = 0; i < CYBOZU_NUM_OF_ARRAY(tbl); i++) {
		const char *pStr = tbl[i];
		printf("prime=%s\n", pStr);
		Fp::init(pStr);
		getMontgomeryCoeffTest();
		invVecTest();
		mul2Test();
		innerProductTest();
		mulAddVecTest(false);
		mulAddVecTest(true);
	sqrLoopTest();
		cstrTest();
		setStrTest();
		streamTest();
		ioModeTest();
		edgeTest();
		convTest();
		compareTest();
		moduloTest(pStr);
		opeTest();
		mulUnitTest();
		powTest();
		powLargeTest();
		powNegTest();
		powFpTest();
		powGmp();
		setArrayTest1();
		setArrayMaskTest1();
		setArrayModTest();
		setByCSPRNGTest();
		getUint64Test();
		getInt64Test();
		getLittleEndianTest();
		divBy2Test();
		getStrTest();
		setHashOfTest();
		serializeTest();
		modpTest();
	}
//	anotherFpTest(mode);
//	setArrayTest2(mode);
//	setArrayMaskTest2(mode);
}

CYBOZU_TEST_AUTO(powRecipSqrt)
{
	const struct {
		const char *p;
		bool fixed; // use the fixed addition chain
	} tbl[] = {
#if MCL_USE_GRUMPKIN == 1
		{ g_fixed_p, true }, // BN_SNARK1
#elif MCL_USE_GRUMPKIN == 2
		{ g_fixed_p, false }, // BN382 (r is 1 mod 4)
#else
#if MCL_SIZEOF_UNIT == 8
		{ "0x1ffffffffffffffffffffff", false }, // 2^89 - 1 (Fp::init fails if Unit is 32-bit)
#endif
		{ "0x7fffffffffffffffffffffffffffffff", false }, // 2^127 - 1
		{ "0xfffffffffffffffffffffffffffffffeffffffffffffffff", false }, // NIST P-192
		{ "0xfffffffffffffffffffffffffffffffffffffffffffffffffffffffefffffc2f", false }, // secp256k1
		{ "0x30644e72e131a029b85045b68181585d97816a916871ca8d3c208c16d87cfd47", true }, // BN_SNARK1
#if MCL_FP_BIT >= 384
		{ "0x1a0111ea397fe69a4b1ba7b6434bacd764774b84f38512bf6730d2a0f6b0f6241eabfffeb153ffffb9feffffffffaaab", true }, // BLS12-381
#endif
#endif
	};
	for (size_t i = 0; i < CYBOZU_NUM_OF_ARRAY(tbl); i++) {
		Fp::init(tbl[i].p);
		const mcl::SquareRoot& sq = Fp::getOp().sq;
		CYBOZU_TEST_ASSERT(sq.is3mod4());
		CYBOZU_TEST_EQUAL(sq.hasFixedChain(), tbl[i].fixed);
		const mpz_class e = (Fp::getOp().mp - 3) / 4;
		Fp a, x, y;
		for (int j = 0; j < 200; j++) {
			switch (j) {
			case 0: a = 0; break;
			case 1: a = 1; break;
			case 2: a = -1; break;
			default: a.setHashOf(&j, sizeof(j)); break;
			}
			Fp::pow(y, a, e);
			sq.powRecipSqrt(x, a);
			CYBOZU_TEST_EQUAL(x, y);
			x = a;
			sq.powRecipSqrt(x, x); // the same variable
			CYBOZU_TEST_EQUAL(x, y);
			Fp::sqr(y, a);
			CYBOZU_TEST_ASSERT(Fp::squareRoot(x, y));
			CYBOZU_TEST_ASSERT(x == a || x == -a);
		}
	}
}

// all the primes of src/prime_tbl.hpp get their id and the precomputed values are correct
CYBOZU_TEST_AUTO(primeTbl)
{
	using namespace mcl::fp;
	int okNum = 0;
	int num = 0; // the number of the primes which fit in Fp
	for (int id = 1; id < PRIME_NUM; id++) {
		const PrimeInfo& info = primeInfoTbl[id];
		if (info.bitSize > MCL_FP_BIT) continue;
		num++;
		mpz_class p;
		mcl::gmp::setArray(p, info.p, (info.bitSize + 63) / 64);
		CYBOZU_TEST_EQUAL(mcl::gmp::getBitSize(p), info.bitSize);
		bool b;
		Fp::init(&b, p);
#if MCL_USE_GRUMPKIN != 0
		// only the p and the r of the fixed curve are accepted
		if (!b) continue;
#endif
		CYBOZU_TEST_ASSERT(b);
		okNum++;
		const Op& op = Fp::getOp();
		CYBOZU_TEST_EQUAL(op.pId, id);
		const mcl::SquareRoot& sq = op.sq;
		CYBOZU_TEST_ASSERT(sq.isPrecomputed());
		CYBOZU_TEST_EQUAL(sq.hasFixedChain(), info.recipSqrtChain != mcl::recip_sqrt::chainNone);
		// the same values as the generic initialization
		mcl::SquareRoot sq2;
		sq2.set(&b, p);
		CYBOZU_TEST_ASSERT(b);
		CYBOZU_TEST_ASSERT(!sq2.isPrecomputed());
		CYBOZU_TEST_ASSERT(sq == sq2);
		Fp a, x, y;
		// sqrtM3 is the value which squareRoot returns
		a = -3;
		if (info.sqrtM3) {
			mpz_class t;
			mcl::gmp::setArray(t, info.sqrtM3, (info.bitSize + 63) / 64);
			CYBOZU_TEST_ASSERT(sq2.get(x, a));
			CYBOZU_TEST_EQUAL(x.getMpz(), t);
		} else {
			CYBOZU_TEST_ASSERT(!sq2.get(x, a));
		}
		for (int j = 0; j < 100; j++) {
			a.setHashOf(&j, sizeof(j));
			Fp::sqr(y, a);
			CYBOZU_TEST_ASSERT(Fp::squareRoot(x, y));
			CYBOZU_TEST_ASSERT(x == a || x == -a);
			CYBOZU_TEST_EQUAL(sq.get(x, a), sq2.get(y, a));
		}
	}
#if MCL_USE_GRUMPKIN != 0
	CYBOZU_TEST_ASSERT(num >= 2);
	CYBOZU_TEST_EQUAL(okNum, 2);
#else
	CYBOZU_TEST_ASSERT(num >= 11);
	CYBOZU_TEST_EQUAL(okNum, num);
	// the primes which are not in the table
	const struct {
		const char *p;
		bool inTbl;
	} tbl[] = {
		{ "0x7fffffffffffffffffffffffffffffff", false }, // 2^127 - 1
		{ "0xfffffffffffffffffffffffffffffffffffffffffffffffeffffe56d", false }, // secp224k1
		{ "0x30644e72e131a029b85045b68181585d97816a916871ca8d3c208c16d87cfd47", true }, // BN_SNARK1.p
	};
	for (size_t i = 0; i < CYBOZU_NUM_OF_ARRAY(tbl); i++) {
		Fp::init(tbl[i].p);
		CYBOZU_TEST_EQUAL(Fp::getOp().pId != PRIME_UNKNOWN, tbl[i].inTbl);
		CYBOZU_TEST_EQUAL(Fp::getOp().sq.isPrecomputed(), tbl[i].inTbl);
	}
	// not a prime
	{
		bool b;
		Fp::init(&b, mpz_class("0x30644e72e131a029b85045b68181585d97816a916871ca8d3c208c16d87cfd49"));
		CYBOZU_TEST_ASSERT(!b);
	}
#endif
}

std::string g_mode;

CYBOZU_TEST_AUTO(main)
{
	mainTest();
}

CYBOZU_TEST_AUTO(convertArrayAsLE)
{
	using namespace mcl::fp;
#if MCL_SIZEOF_UNIT == 4
	const Unit src[] = { 0x12345678, 0xaabbccdd, 0xffeeddcc, 0x87654321 };
#else
	const Unit src[] = { uint64_t(0xaabbccdd12345678ull), uint64_t(0x87654321ffeeddcc) };
#endif
	const uint8_t ok[] = { 0x78, 0x56, 0x34, 0x12, 0xdd, 0xcc, 0xbb, 0xaa, 0xcc, 0xdd, 0xee, 0xff, 0x21, 0x43, 0x65, 0x87 };
	const size_t dstN = 2;
	mcl::Unit dst[dstN];
	for (size_t i = 1; i <= sizeof(dst); i++) {
		memset(dst, 0xff, sizeof(dst));
		mcl::fp::convertArrayAsLE(dst, dstN, ok, i);
		if (i < sizeof(Unit)) {
			CYBOZU_TEST_EQUAL(src[0] & ((uint64_t(1) << (i * 8)) - 1), dst[0]);
			CYBOZU_TEST_EQUAL(dst[1], 0u);
			continue;
		}
		CYBOZU_TEST_EQUAL(dst[0], src[0]);
		if (i == sizeof(Unit)) {
			CYBOZU_TEST_EQUAL(dst[1], 0u);
			continue;
		}
		if (i < sizeof(dst)) {
			CYBOZU_TEST_EQUAL(src[1] & ((uint64_t(1) << ((i - sizeof(Unit)) * 8)) - 1), dst[1]);
			continue;
		}
		CYBOZU_TEST_EQUAL(src[1], dst[1]);
	}
	dst[0] = 1;
	mcl::fp::convertArrayAsLE(dst, 0, ok, 1);
	CYBOZU_TEST_EQUAL(dst[0], 1u);
}

int main(int argc, char *argv[])
	try
{
	return cybozu::test::autoRun.run(argc, argv);
} catch (std::exception& e) {
	printf("ERR %s\n", e.what());
	return 1;
}
