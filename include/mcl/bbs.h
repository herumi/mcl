#pragma once
/**
	@file
	@brief BBS signature (draft-irtf-cfrg-bbs-signatures-12)
	@author MITSUNARI Shigeo(@herumi)
	@license modified new BSD license
	http://opensource.org/licenses/BSD-3-Clause
*/
#include <mcl/bn_c384_256.h>

#ifdef __cplusplus
extern "C" {
#endif

enum {
	BBS_BLS12381_SHA256 = 0, // BBS_BLS12381G1_XMD:SHA-256_SSWU_RO_
	BBS_BLS12381_SHAKE256 = 1 // BBS_BLS12381G1_XOF:SHAKE-256_SSWU_RO_ (not supported yet)
};

struct bbsSecretKey {
	mclBnFr v;
};

struct bbsPublicKey {
	mclBnG2 v;
};

struct bbsSignature {
	mclBnG1 A;
	mclBnFr e;
};

/*
	size of the structures
	These types are arrays of integers without padding, so a binding of another language has only to know the sizes.
*/
MCL_DLL_API mclSize bbsSizeofSecretKey();
MCL_DLL_API mclSize bbsSizeofPublicKey();
MCL_DLL_API mclSize bbsSizeofSignature();

/*
	size of the octet strings defined by the spec
	secret key: 32, public key: 96, signature: 80
*/
MCL_DLL_API mclSize bbsGetSecretKeySerializeByteSize();
MCL_DLL_API mclSize bbsGetPublicKeySerializeByteSize();
MCL_DLL_API mclSize bbsGetSignatureSerializeByteSize();
/*
	size of a proof for undiscN undisclosed messages
	3 * 48 + (4 + undiscN) * 32
*/
MCL_DLL_API mclSize bbsGetProofSize(uint32_t undiscN);

/*
	deserialize
	return read size if success else 0
	bbsDeserializeSecretKey fails if the value is zero or not less than r.
	bbsDeserializePublicKey fails if the point is the identity or not in G2.
	bbsDeserializeSignature fails if A is the identity or not in G1, or e is zero.
*/
MCL_DLL_API mclSize bbsDeserializeSecretKey(bbsSecretKey *x, const void *buf, mclSize bufSize);
MCL_DLL_API mclSize bbsDeserializePublicKey(bbsPublicKey *x, const void *buf, mclSize bufSize);
MCL_DLL_API mclSize bbsDeserializeSignature(bbsSignature *x, const void *buf, mclSize bufSize);

/*
	serialize
	return written byte if sucess else 0
*/
MCL_DLL_API mclSize bbsSerializeSecretKey(void *buf, mclSize maxBufSize, const bbsSecretKey *x);
MCL_DLL_API mclSize bbsSerializePublicKey(void *buf, mclSize maxBufSize, const bbsPublicKey *x);
MCL_DLL_API mclSize bbsSerializeSignature(void *buf, mclSize maxBufSize, const bbsSignature *x);

MCL_DLL_API bool bbsIsEqualSecretKey(const bbsSecretKey *lhs, const bbsSecretKey *rhs);
MCL_DLL_API bool bbsIsEqualPublicKey(const bbsPublicKey *lhs, const bbsPublicKey *rhs);
MCL_DLL_API bool bbsIsEqualSignature(const bbsSignature *lhs, const bbsSignature *rhs);

/*
	initialize the library
	cipherSuite: BBS_BLS12381_SHA256
	maxMsgN: max number of messages. maxMsgN + 1 generators are computed and cached.
	Sign/Verify/ProofGen/ProofVerify fail if the number of messages is larger than maxMsgN.
	bbsInit can be called again with a larger maxMsgN to extend the generators.
	bbsInit and bbsTerm are not thread safe. Do not call them while other functions are running.
	Return:
		true: success
*/
MCL_DLL_API bool bbsInit(int cipherSuite, uint32_t maxMsgN);

/*
	free the generators allocated by bbsInit
	It is safe to call it twice. bbsInit can be called again after bbsTerm.
*/
MCL_DLL_API void bbsTerm();

/*
	KeyGen of the spec
	Input:
		keyMaterial: secret octet string. keyMaterialSize >= 32
		keyInfo: optional (NULL with keyInfoSize = 0). keyInfoSize <= 65535
		keyDst: optional. the default (ciphersuite_id || "KEYGEN_DST_") is used if keyDst is NULL.
	Output:
		sec: secret key
	Return:
		true: success
*/
MCL_DLL_API bool bbsKeyGen(bbsSecretKey *sec, const uint8_t *keyMaterial, mclSize keyMaterialSize, const uint8_t *keyInfo, mclSize keyInfoSize, const uint8_t *keyDst, mclSize keyDstSize);

// generate a secret key by CSPRNG
MCL_DLL_API bool bbsInitSecretKey(bbsSecretKey *sec);

// SkToPk of the spec
MCL_DLL_API bool bbsGetPublicKey(bbsPublicKey *pub, const bbsSecretKey *sec);

/*
	Sign of the spec
	Input:
		sec: secret key
		pub: public key
		header: optional (NULL with headerSize = 0)
		msgs: concatenated message byte array (msg[0] || msg[1] || ... || msg[msgN-1])
		msgSize: array storing size of each message (msgSize[i] is size of msg[i])
		msgN: number of messages
	Output:
		sig: generated signature
	Return:
		true: success
*/
MCL_DLL_API bool bbsSign(bbsSignature *sig, const bbsSecretKey *sec, const bbsPublicKey *pub, const uint8_t *header, mclSize headerSize, const uint8_t *msgs, const uint32_t *msgSize, uint32_t msgN);

/*
	Verify of the spec
	Input:
		sig: signature
		pub: public key
		header: optional (NULL with headerSize = 0)
		msgs: concatenated message byte array (msg[0] || msg[1] || ... || msg[msgN-1])
		msgSize: array storing size of each message (msgSize[i] is size of msg[i])
		msgN: number of messages
	Return:
		true: valid
*/
MCL_DLL_API bool bbsVerify(const bbsSignature *sig, const bbsPublicKey *pub, const uint8_t *header, mclSize headerSize, const uint8_t *msgs, const uint32_t *msgSize, uint32_t msgN);

/*
	ProofGen of the spec
	Input:
		maxProofSize: size of the buffer proof. It must be at least bbsGetProofSize(msgN - discN).
		pub: public key
		sig: signature for (header, msgs). This function does not verify sig, so call bbsVerify in advance if it is untrusted.
		header: the header used at bbsSign (NULL with headerSize = 0 if not used)
		ph: presentation header. optional (NULL with phSize = 0)
		msgs: concatenated message byte array (msg[0] || msg[1] || ... || msg[msgN-1])
		msgSize: array storing size of each message (msgSize[i] is size of msg[i])
		msgN: number of messages
		discIdxs: indexes of the disclosed messages in strictly ascending order
		discN: number of the disclosed messages
	Output:
		proof: generated proof
	Return:
		written size if success else 0
*/
MCL_DLL_API mclSize bbsProofGen(uint8_t *proof, mclSize maxProofSize, const bbsPublicKey *pub, const bbsSignature *sig, const uint8_t *header, mclSize headerSize, const uint8_t *ph, mclSize phSize, const uint8_t *msgs, const uint32_t *msgSize, uint32_t msgN, const uint32_t *discIdxs, uint32_t discN);

/*
	ProofVerify of the spec
	Input:
		pub: public key
		proof: proof generated by bbsProofGen
		header: the header used at bbsSign (NULL with headerSize = 0 if not used)
		ph: the presentation header used at bbsProofGen (NULL with phSize = 0 if not used)
		discMsgs: concatenated disclosed message byte array (msg[discIdxs[0]] || ... || msg[discIdxs[discN-1]])
		discMsgSize: array storing size of each disclosed message
		discIdxs: indexes of the disclosed messages in strictly ascending order
		discN: number of the disclosed messages
	The number of the signed messages is computed from proofSize and discN.
	Return:
		true: valid
*/
MCL_DLL_API bool bbsProofVerify(const bbsPublicKey *pub, const uint8_t *proof, mclSize proofSize, const uint8_t *header, mclSize headerSize, const uint8_t *ph, mclSize phSize, const uint8_t *discMsgs, const uint32_t *discMsgSize, const uint32_t *discIdxs, uint32_t discN);

/*
	functions for scalar messages (Core operations of the spec)
	A message is given as a scalar instead of an octet string.
	- bbsMsgToFr maps an octet string to a scalar in the same way as bbsSign (messages_to_scalars of the spec).
	  The functions with the scalars made by bbsMsgToFr are equivalent to the functions for octet strings.
	- bbsUint64ToFr sets an integer without hashing. This is not defined in the spec.
	  It is necessary for the predicates of bbsProofGenEx.
	These functions must be called after bbsInit.
*/
MCL_DLL_API void bbsMsgToFr(mclBnFr *x, const uint8_t *msg, mclSize msgSize);
MCL_DLL_API void bbsUint64ToFr(mclBnFr *x, uint64_t v);

MCL_DLL_API bool bbsSignFr(bbsSignature *sig, const bbsSecretKey *sec, const bbsPublicKey *pub, const uint8_t *header, mclSize headerSize, const mclBnFr *msgs, uint32_t msgN);
MCL_DLL_API bool bbsVerifyFr(const bbsSignature *sig, const bbsPublicKey *pub, const uint8_t *header, mclSize headerSize, const mclBnFr *msgs, uint32_t msgN);
MCL_DLL_API mclSize bbsProofGenFr(uint8_t *proof, mclSize maxProofSize, const bbsPublicKey *pub, const bbsSignature *sig, const uint8_t *header, mclSize headerSize, const uint8_t *ph, mclSize phSize, const mclBnFr *msgs, uint32_t msgN, const uint32_t *discIdxs, uint32_t discN);
MCL_DLL_API bool bbsProofVerifyFr(const bbsPublicKey *pub, const uint8_t *proof, mclSize proofSize, const uint8_t *header, mclSize headerSize, const uint8_t *ph, mclSize phSize, const mclBnFr *discMsgs, const uint32_t *discIdxs, uint32_t discN);

/*
	extension which is not defined in the spec
	proof with range predicates for undisclosed integer messages

	A proof of bbsProofGenEx shows the predicates for the undisclosed messages in zero-knowledge
	in addition to the statements of bbsProofGen.
	A predicate is a range condition on a linear combination
		x = sum_{k < termN} coef[k] * msgs[idx[k]]
	of undisclosed integer messages with public coefficients.
	The messages of a predicate must be integers set by bbsUint64ToFr.
	e.g. a condition of the age by the signed year, month and day of the birthday : x = 512 * year + 32 * month + day

	The proof consists of
	- a proof of the spec whose presentation header binds the following values
	- a Pedersen commitment C = Y_0 * s + Y_1 * x to each distinct linear combination x of the predicates
	  and a proof that x is the linear combination of the signed messages (the committed disclosure of draft-irtf-cfrg-bbs-blind-signatures-03)
	- a proof that x - bound or bound - x is in [0, 2^bitN) by the commitments to the bits and OR-proofs
	The size is bbsGetProofSize(undiscN) + 80 * (number of distinct linear combinations) + sum of (144 * bitN - 48).

	The arithmetic is exact because x < termN * 2^32 * 2^64 <= 2^99 is less than the order of the group.
	x may exceed 2^64, but bound is a uint64_t, so a predicate can only state that x is in [bound, bound + 2^bitN) or in (bound - 2^bitN, bound].
*/
enum {
	BBS_PRED_GE = 0, // 0 <= x - bound < 2^bitN
	BBS_PRED_LE = 1 // 0 <= bound - x < 2^bitN
};

#define BBS_PRED_MAX_TERM 8

typedef struct {
	uint64_t bound;
	uint32_t coef[BBS_PRED_MAX_TERM]; // coefficients of the linear combination. 1 <= coef[k] for k < termN, 0 for k >= termN
	uint32_t idx[BBS_PRED_MAX_TERM]; // indices of undisclosed integer messages. strictly increasing for k < termN, 0 for k >= termN
	uint32_t termN; // 1 <= termN <= BBS_PRED_MAX_TERM
	uint32_t type; // BBS_PRED_GE or BBS_PRED_LE
	uint32_t bitN; // 1 <= bitN <= 64
	uint32_t reserved; // must be 0
} bbsPredicate;

/*
	size of a proof of bbsProofGenEx
	return 0 if preds is invalid
*/
MCL_DLL_API mclSize bbsGetProofExSize(uint32_t undiscN, const bbsPredicate *preds, uint32_t predN);

/*
	generate a proof with predicates
	Input:
		msgs: scalars of all messages
		preds: predicates sorted by the linear combination (termN, idx[], coef[]) in lexicographic ascending order.
		       Several predicates may have the same linear combination (they share the commitment).
		       idx[k] must be an index of an undisclosed message.
		the other parameters are the same as bbsProofGenFr
	Return:
		written size if success else 0
		0 is returned if a predicate does not hold.
*/
MCL_DLL_API mclSize bbsProofGenEx(uint8_t *proof, mclSize maxProofSize, const bbsPublicKey *pub, const bbsSignature *sig, const uint8_t *header, mclSize headerSize, const uint8_t *ph, mclSize phSize, const mclBnFr *msgs, uint32_t msgN, const uint32_t *discIdxs, uint32_t discN, const bbsPredicate *preds, uint32_t predN);

/*
	verify a proof with predicates
	preds must be the same as those of bbsProofGenEx.
	Return:
		true: valid
*/
MCL_DLL_API bool bbsProofVerifyEx(const bbsPublicKey *pub, const uint8_t *proof, mclSize proofSize, const uint8_t *header, mclSize headerSize, const uint8_t *ph, mclSize phSize, const mclBnFr *discMsgs, const uint32_t *discIdxs, uint32_t discN, const bbsPredicate *preds, uint32_t predN);

/*
	extension which is not defined in the spec
	signature on a commitment (blind issuance) and proof with a commitment to undisclosed messages

	A holder who does not show some messages to the signer makes
		C = sum_k H[idx_k] * m_k
	for these messages with the generators H of bbsGetGenerators and sends C to the signer.
	One of the messages should be a random scalar so that C hides the other messages.
	bbsSignCommitment signs C and the messages of the signer.
	The signature is a signature of the spec for all the messages, so the holder who knows all of them
	uses bbsVerifyFr, bbsProofGenFr, etc. as usual, where the random scalar is one of the undisclosed messages.
*/

/*
	get the generators of the spec
	Input:
		msgN: number of messages (msgN <= maxMsgN of bbsInit)
	Output:
		Q1: Q_1 of the spec. optional (NULL if not necessary)
		H: array of size msgN. H[i] is the generator of msgs[i] (H_(i+1) of the spec)
	Return:
		true: success
*/
MCL_DLL_API bool bbsGetGenerators(mclBnG1 *Q1, mclBnG1 *H, uint32_t msgN);

/*
	sign a commitment of the holder and the messages of the signer
		B = P1 + Q_1 * domain + C + sum_k H[idxs[k]] * msgs[k], A = B * (1 / (SK + e))
	e is computed from sec, C, idxs, msgs and domain (it is not e of bbsSign).
	Input:
		sec: secret key
		pub: public key
		header: optional (NULL with headerSize = 0)
		C: commitment made by the holder to the messages whose indexes are not in idxs
		msgN: number of all messages (those of the holder and those of the signer)
		msgs: scalars of the messages of the signer
		idxs: indexes of msgs in strictly ascending order (idxs[k] < msgN)
		n: number of the messages of the signer (n <= msgN)
	Output:
		sig: generated signature
	Return:
		true: success
	The signer MUST verify in advance that the holder knows the opening of C for the generators H[i] with i not in idxs
	(a proof of knowledge is not a part of this function).
	Otherwise the holder can make C which cancels the messages of the signer and get a signature on other messages at idxs.
*/
MCL_DLL_API bool bbsSignCommitment(bbsSignature *sig, const bbsSecretKey *sec, const bbsPublicKey *pub, const uint8_t *header, mclSize headerSize, const mclBnG1 *C, uint32_t msgN, const mclBnFr *msgs, const uint32_t *idxs, uint32_t n);

/*
	proof with a commitment to undisclosed messages
	A proof of bbsProofGenCom shows in addition to the statements of bbsProofGenFr that
		commX = sum_{k < comN} comGens[k] * msgs[comIdxs[k]] + comGens[comN] * t
	commits to the signed messages msgs[comIdxs[k]]. commX is in the proof (see bbsGetProofComCommitment).
	commX can be given to another proof system to show a statement on these messages.
	The proof consists of a proof of the spec whose presentation header binds comIdxs, comGens, commX and
	the first message of the sigma protocol for commX, followed by commX and the response for t.
	The size is bbsGetProofSize(undiscN) + 80.

	comGens are chosen by the application.
	Nobody may know a non-trivial linear relation sum_{k <= comN} a_k * comGens[k] = 0 among all of them.
	It is not enough that the discrete logarithm of each pair is unknown :
	if comGens[2] = comGens[0] + comGens[1], then (m_0, m_1, t) and (m_0 + d, m_1 + d, t - d) have the same commX,
	so commX does not bind the messages and the other proof system can show a statement on other values.
	Make each generator by hash-to-curve of a string which contains the name of the application (the purpose) and the index k,
	e.g. mclBnG1_hashAndMapTo(&comGens[k], s, size) with s = "<application>.<purpose>.<k>", and do not derive one from another.
	commX may be the identity (e.g. all the committed messages and t are zero).
*/
// size of a proof of bbsProofGenCom for undiscN undisclosed messages
MCL_DLL_API mclSize bbsGetProofComSize(uint32_t undiscN);

/*
	generate a proof with a commitment
	Input:
		comGens: array of comN + 1 generators. the last one is for the blinding factor t.
		comIdxs: indexes of the committed messages in strictly ascending order. They must be undisclosed.
		comN: number of the committed messages (comN >= 1)
		t: blinding factor of commX. It must be uniformly random and kept secret.
		the other parameters are the same as bbsProofGenFr
	Return:
		written size if success else 0
*/
MCL_DLL_API mclSize bbsProofGenCom(uint8_t *proof, mclSize maxProofSize, const bbsPublicKey *pub, const bbsSignature *sig, const uint8_t *header, mclSize headerSize, const uint8_t *ph, mclSize phSize, const mclBnFr *msgs, uint32_t msgN, const uint32_t *discIdxs, uint32_t discN, const mclBnG1 *comGens, const uint32_t *comIdxs, uint32_t comN, const mclBnFr *t);

/*
	verify a proof with a commitment
	comGens, comIdxs and comN must be the same as those of bbsProofGenCom.
	Return:
		true: valid
*/
MCL_DLL_API bool bbsProofVerifyCom(const bbsPublicKey *pub, const uint8_t *proof, mclSize proofSize, const uint8_t *header, mclSize headerSize, const uint8_t *ph, mclSize phSize, const mclBnFr *discMsgs, const uint32_t *discIdxs, uint32_t discN, const mclBnG1 *comGens, const uint32_t *comIdxs, uint32_t comN);

/*
	get commX in a proof of bbsProofGenCom
	This function does not verify the proof.
	Return:
		true: success
*/
MCL_DLL_API bool bbsGetProofComCommitment(mclBnG1 *commX, const uint8_t *proof, mclSize proofSize);

#ifdef __cplusplus
} // extern "C"
#endif
