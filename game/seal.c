/* SPDX-License-Identifier: GPL-3.0-or-later
 * opeNice2 - sealed messages, see seal.h. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <bcrypt.h>
#include <string.h>
#include "seal.h"

#define OK(x)   ((x) >= 0)
#define ROUNDS  300000                   /* of PBKDF2: about 0.1 s */

static BCRYPT_ALG_HANDLE g_dh, g_aes, g_mac;
static BCRYPT_KEY_HANDLE g_pair;
static unsigned char g_pub[SEAL_PUB], g_word[32], g_salt[SEAL_SALT];

static int ready(void)
{
    if (g_mac)
        return 1;
    return OK(BCryptOpenAlgorithmProvider(&g_dh, BCRYPT_ECDH_P256_ALGORITHM, NULL, 0))
        && OK(BCryptOpenAlgorithmProvider(&g_aes, BCRYPT_AES_ALGORITHM, NULL, 0))
        && OK(BCryptSetProperty(g_aes, BCRYPT_CHAINING_MODE, (PUCHAR)BCRYPT_CHAIN_MODE_GCM, sizeof BCRYPT_CHAIN_MODE_GCM, 0))
        && OK(BCryptOpenAlgorithmProvider(&g_mac, BCRYPT_SHA256_ALGORITHM, NULL, BCRYPT_ALG_HANDLE_HMAC_FLAG));
}

int seal_random(void *out, int n) { return OK(BCryptGenRandom(NULL, out, (ULONG)n, BCRYPT_USE_SYSTEM_PREFERRED_RNG)); }

void seal_end(void)
{
    if (g_pair)
        BCryptDestroyKey(g_pair), g_pair = NULL;
    SecureZeroMemory(g_word, sizeof g_word);
}

int seal_begin(void)
{
    unsigned char blob[sizeof(BCRYPT_ECCKEY_BLOB) + SEAL_PUB];
    ULONG got = 0;
    seal_end();
    if (!ready() || !OK(BCryptGenerateKeyPair(g_dh, &g_pair, 256, 0)) || !OK(BCryptFinalizeKeyPair(g_pair, 0))
        || !OK(BCryptExportKey(g_pair, NULL, BCRYPT_ECCPUBLIC_BLOB, blob, sizeof blob, &got, 0)) || got != sizeof blob)
        return 0;
    memcpy(g_pub, blob + sizeof(BCRYPT_ECCKEY_BLOB), SEAL_PUB);
    return 1;
}

const unsigned char *seal_own(void) { return g_pub; }

int seal_password(const char *word, const unsigned char salt[SEAL_SALT])
{
    memcpy(g_salt, salt, SEAL_SALT), memset(g_word, 0, sizeof g_word);
    if (!word[0])
        return 1;
    return ready() && OK(BCryptDeriveKeyPBKDF2(g_mac, (PUCHAR)word, (ULONG)strlen(word), g_salt, SEAL_SALT, ROUNDS, g_word, sizeof g_word, 0));
}

static int mac(const unsigned char key[32], const unsigned char *data, int n, unsigned char out[32])
{
    return OK(BCryptHash(g_mac, (PUCHAR)key, 32, (PUCHAR)data, (ULONG)n, out, 32));
}

static int direction(const unsigned char root[32], const unsigned char *from, const unsigned char *to, void **key)
{
    static const char what[] = "opeNice2 message 1";
    unsigned char text[sizeof what + 2 * SEAL_PUB], k[32];
    int fine;
    memcpy(text, what, sizeof what), memcpy(text + sizeof what, from, SEAL_PUB), memcpy(text + sizeof what + SEAL_PUB, to, SEAL_PUB);
    fine = mac(root, text, sizeof text, k) && OK(BCryptGenerateSymmetricKey(g_aes, (BCRYPT_KEY_HANDLE *)key, NULL, 0, k, sizeof k, 0));
    SecureZeroMemory(k, sizeof k);
    return fine;
}

static unsigned name_of(const unsigned char *pub) { return pub[0] | pub[1] << 8 | pub[2] << 16 | (unsigned)pub[3] << 24; }

int seal_meet(seal_link *l, const unsigned char pub[SEAL_PUB])
{
    unsigned char blob[sizeof(BCRYPT_ECCKEY_BLOB) + SEAL_PUB], mix[32 + SEAL_SALT], root[32];
    BCRYPT_ECCKEY_BLOB head = {BCRYPT_ECDH_PUBLIC_P256_MAGIC, 32};
    BCRYPT_KEY_HANDLE other = NULL;
    BCRYPT_SECRET_HANDLE secret = NULL;
    BCryptBuffer hash = {sizeof BCRYPT_SHA256_ALGORITHM, KDF_HASH_ALGORITHM, BCRYPT_SHA256_ALGORITHM};      /* without it: SHA-1 */
    BCryptBufferDesc how = {BCRYPTBUFFER_VERSION, 1, &hash};
    ULONG got = 0;
    int fine;
    memset(l, 0, sizeof *l);
    if (!g_pair || !memcmp(pub, g_pub, SEAL_PUB))        /* our own key back: somebody holds up a mirror */
        return 0;
    memcpy(blob, &head, sizeof head), memcpy(blob + sizeof head, pub, SEAL_PUB);
    fine = OK(BCryptImportKeyPair(g_dh, NULL, BCRYPT_ECCPUBLIC_BLOB, &other, blob, sizeof blob, 0))          /* looks whether the point is on the curve */
        && OK(BCryptSecretAgreement(g_pair, other, &secret, 0)) && OK(BCryptDeriveKey(secret, BCRYPT_KDF_HASH, &how, mix, 32, &got, 0)) && got == 32;
    if (fine) {
        memcpy(mix + 32, g_salt, SEAL_SALT);
        fine = mac(g_word, mix, sizeof mix, root) && direction(root, g_pub, pub, &l->out) && direction(root, pub, g_pub, &l->in);
    }
    if (secret)
        BCryptDestroySecret(secret);
    if (other)
        BCryptDestroyKey(other);
    SecureZeroMemory(mix, sizeof mix), SecureZeroMemory(root, sizeof root);
    memcpy(l->pub, pub, SEAL_PUB), l->id = name_of(pub), l->own = name_of(g_pub);
    if (!fine)
        seal_part(l);
    return fine;
}

void seal_part(seal_link *l)
{
    if (l->out)
        BCryptDestroyKey(l->out);
    if (l->in)
        BCryptDestroyKey(l->in);
    memset(l, 0, sizeof *l);
}

static void prepare(BCRYPT_AUTHENTICATED_CIPHER_MODE_INFO *a, unsigned char nonce[12], unsigned char *b, int head, unsigned char *tag)
{
    BCRYPT_INIT_AUTH_MODE_INFO(*a);
    memset(nonce, 0, 4), memcpy(nonce + 4, b + SEAL_CTR, 8);
    a->pbNonce = nonce, a->cbNonce = 12, a->pbAuthData = b, a->cbAuthData = (ULONG)head, a->pbTag = tag, a->cbTag = SEAL_TAG;
}

int seal_close(seal_link *l, unsigned char *b, int head, int n, int room)
{
    BCRYPT_AUTHENTICATED_CIPHER_MODE_INFO a;
    unsigned char nonce[12];
    ULONG got = 0;
    int i;
    if (!l->out || head < SEAL_CTR + 8 || n < head || n + SEAL_TAG > room)
        return 0;
    for (l->sent++, i = 0; i < 8; i++)                   /* never twice: the keys are only used as long as this counter lives */
        b[SEAL_CTR + i] = (unsigned char)(l->sent >> 8 * i);
    prepare(&a, nonce, b, head, b + n);
    return OK(BCryptEncrypt(l->out, b + head, (ULONG)(n - head), &a, NULL, 0, b + head, (ULONG)(n - head), &got, 0)) && (int)got == n - head ? n + SEAL_TAG : 0;
}

int seal_open(seal_link *l, unsigned char *b, int head, int n)
{
    BCRYPT_AUTHENTICATED_CIPHER_MODE_INFO a;
    unsigned char nonce[12];
    unsigned long long count = 0;
    ULONG got = 0;
    int i, body = n - head - SEAL_TAG;
    if (!l->in || head < SEAL_CTR + 8 || body < 0)
        return 0;
    for (i = 0; i < 8; i++)
        count |= (unsigned long long)b[SEAL_CTR + i] << 8 * i;
    if (!count || (count <= l->top && (l->top - count > 63 || l->seen >> (l->top - count) & 1)))
        return 0;                                        /* had it, or too old to know */
    prepare(&a, nonce, b, head, b + head + body);
    if (!OK(BCryptDecrypt(l->in, b + head, (ULONG)body, &a, NULL, 0, b + head, (ULONG)body, &got, 0)) || (int)got != body)
        return 0;
    if (count > l->top)
        l->seen = count - l->top > 63 ? 1 : l->seen << (count - l->top) | 1, l->top = count;
    else
        l->seen |= 1ull << (l->top - count);
    return head + body;
}
