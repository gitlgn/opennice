/* SPDX-License-Identifier: GPL-3.0-or-later
 * opennice - sealed messages between two computers, made of what Windows brings (CNG, bcrypt.dll): a new pair of keys
 * (ECDH, P-256) for every game that is opened or joined, AES-256-GCM with keys for each direction, a counter that
 * refuses what was seen before. The password of a game, stretched with PBKDF2, goes into the keys: without it nothing
 * can be opened, and it never travels. See docs/multiplayer.md. */
#ifndef N2_SEAL_H
#define N2_SEAL_H

#define SEAL_PUB  64
#define SEAL_SALT 16
#define SEAL_TAG  16                     /* a sealed message is so much longer */
#define SEAL_CTR  9                      /* place of the counter (8 bytes) in a message's head */

typedef struct {
    unsigned char pub[SEAL_PUB];         /* the other side's public key */
    unsigned id, own;                    /* names in the messages: the other side's, ours */
    void *out, *in;                      /* keys by direction */
    unsigned long long sent, top, seen;  /* counters; seen: a bit for each of the 64 up to top */
} seal_link;

int seal_begin(void);                    /* a new pair of keys; links made before are of no use any more. 0 = Windows refuses */
void seal_end(void);
const unsigned char *seal_own(void);     /* the public one */
int seal_random(void *out, int n);
int seal_password(const char *word, const unsigned char salt[SEAL_SALT]);   /* for links made from now on; "" = none */
int seal_meet(seal_link *l, const unsigned char pub[SEAL_PUB]);             /* 0 = no valid key */
void seal_part(seal_link *l);
/* head bytes stay readable but cannot be changed either; the counter is written into them. Result: the whole length, 0 = failed */
int seal_close(seal_link *l, unsigned char *b, int head, int n, int room);
int seal_open(seal_link *l, unsigned char *b, int head, int n);             /* the length without the tag; 0 = refused */
#endif
