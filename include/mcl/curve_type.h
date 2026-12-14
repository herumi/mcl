#pragma once
/**
	@file
	@brief curve type
	@author MITSUNARI Shigeo(@herumi)
	@license modified new BSD license
	http://opensource.org/licenses/BSD-3-Clause
*/

enum {
	MCL_BN254 = 0,
	MCL_BN381_1 = 1, // old name of MCL_BN382
	MCL_BN382 = MCL_BN381_1, // z = -(2^94 + 2^76 + 2^72 + 1), p and r are 382 bits (not MCL_BN381_2)
	MCL_BN381_2 = 2, // deprecated
	MCL_BN462 = 3, // requires MCL_FP_BIT >= 462 (not tested regularly)
	MCL_BN_SNARK1 = 4,
	MCL_BLS12_381 = 5,
	MCL_BN160 = 6, // deprecated
	MCL_BLS12_461 = 7, // requires MCL_FP_BIT >= 462 (not tested regularly)
	MCL_BLS12_377 = 8,
	MCL_BN_P256 = 9, // deprecated

	/*
		for only G1
		the size of curve must be <= MCL_FP_BIT
	*/
	MCL_EC_BEGIN = 100,
	MCL_SECP192K1 = MCL_EC_BEGIN, // deprecated
	MCL_SECP224K1 = 101, // deprecated
	MCL_SECP256K1 = 102,
	MCL_SECP384R1 = 103,
	MCL_SECP521R1 = 104, // deprecated
	MCL_NIST_P192 = 105, // deprecated
	MCL_NIST_P224 = 106, // deprecated
	MCL_NIST_P256 = 107,
	MCL_SECP160K1 = 108, // deprecated
	MCL_P160_1 = 109, // deprecated
	MCL_GRUMPKIN = 110, // y^2 = x^3 - 17 over the Fr of BN_SNARK1, the order is the p of BN_SNARK1 (the 2-cycle with BN_SNARK1, class GG)
	MCL_GRUMPKIN382 = 111, // y^2 = x^3 + 2 over the Fr of BN382, the order is the p of BN382 (the 2-cycle with BN382, class GG)
	MCL_EC_END = MCL_GRUMPKIN382 + 1,
	MCL_NIST_P384 = MCL_SECP384R1,
	MCL_NIST_P521 = MCL_SECP521R1 // deprecated
};

/*
	remark : if irtf-cfrg-hash-to-curve is compeletely fixed, then
	MCL_MAP_TO_MODE_WB19, MCL_MAP_TO_MODE_HASH_TO_CURVE_0? will be removed and
	only MCL_MAP_TO_MODE_HASH_TO_CURVE will be available.
*/
enum {
	MCL_MAP_TO_MODE_ORIGINAL, // see MapTo::calcBN
	MCL_MAP_TO_MODE_TRY_AND_INC, // try-and-incremental-x
	MCL_MAP_TO_MODE_ETH2, // (deprecated) old eth2.0 spec
	MCL_MAP_TO_MODE_WB19, // (deprecated) used in new eth2.0 spec
	MCL_MAP_TO_MODE_HASH_TO_CURVE_05 = MCL_MAP_TO_MODE_WB19, // (deprecated) draft-irtf-cfrg-hash-to-curve-05
	MCL_MAP_TO_MODE_HASH_TO_CURVE_06, // (deprecated) draft-irtf-cfrg-hash-to-curve-06
	MCL_MAP_TO_MODE_HASH_TO_CURVE_07 = 5, /* don't change this value! */ // draft-irtf-cfrg-hash-to-curve-07
	MCL_MAP_TO_MODE_HASH_TO_CURVE = MCL_MAP_TO_MODE_HASH_TO_CURVE_07, // the latset version
	MCL_MAP_TO_MODE_ETH2_LEGACY // (deprecated) backwards compatible version of MCL_MAP_TO_MODE_ETH2 with commit 730c50d4eaff1e0d685a92ac8c896e873749471b
};

