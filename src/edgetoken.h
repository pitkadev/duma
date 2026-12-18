// SPDX-License-Identifier: LGPL-3.0-only
// A port of edge-tts (https://github.com/rany2/edge-tts, LGPLv3), see LICENSES/LGPL-3.0.txt.
#pragma once
// Sec-MS-GEC v2 token for Microsoft Edge's read-aloud voices: a port of edge-tts 7.4.2 (drm.py,
// generate_sec_ms_gec_v2). Plain C++, no Arduino: tools/edgetoken_test.cpp checks it on a PC against
// the Python original.
#include <stdint.h>
#include <stdio.h>
#include <string.h>

namespace edgetoken {

static const char *CLIENT_TOKEN = "6A5AA1D4EAFF4E9FB37E23D68491D6F4";

static const uint32_t SHA_INITIAL[8] = {0x6A09E667, 0xBB67AE85, 0x3C6EF372, 0xA54FF53A,
                                        0x510E527F, 0x9B05688C, 0x1F83D9AB, 0x5BE0CD19};
static const uint32_t SHA_STATE[8] = {0xFD9FBEA2, 0x91243CE7, 0xBE499094, 0xCD2E1E0A,
                                      0x6C006F49, 0x04BD35AB, 0xFEB0A7E4, 0x03EFFBD2};
static const uint32_t SHA_SCHEDULE[14] = {0xEB24BF9E, 0x1558691F, 0xA0C09EE2, 0x0CFA32BA, 0xA622EE8C,
                                          0xD1DD9491, 0xC0DD25A0, 0xF9E70AB6, 0xF0C31573, 0x7058CE4E,
                                          0x7188E606, 0x00E5AB33, 0xD258B060, 0x72766564};
static const uint32_t K[64] = {
    0x428A2F98, 0x71374491, 0xB5C0FBCF, 0xE9B5DBA5, 0x3956C25B, 0x59F111F1, 0x923F82A4, 0xAB1C5ED5,
    0xD807AA98, 0x12835B01, 0x243185BE, 0x550C7DC3, 0x72BE5D74, 0x80DEB1FE, 0x9BDC06A7, 0xC19BF174,
    0xE49B69C1, 0xEFBE4786, 0x0FC19DC6, 0x240CA1CC, 0x2DE92C6F, 0x4A7484AA, 0x5CB0A9DC, 0x76F988DA,
    0x983E5152, 0xA831C66D, 0xB00327C8, 0xBF597FC7, 0xC6E00BF3, 0xD5A79147, 0x06CA6351, 0x14292967,
    0x27B70A85, 0x2E1B2138, 0x4D2C6DFC, 0x53380D13, 0x650A7354, 0x766A0ABB, 0x81C2C92E, 0x92722C85,
    0xA2BFE8A1, 0xA81A664B, 0xC24B8B70, 0xC76C51A3, 0xD192E819, 0xD6990624, 0xF40E3585, 0x106AA070,
    0x19A4C116, 0x1E376C08, 0x2748774C, 0x34B0BCB5, 0x391C0CB3, 0x4ED8AA4A, 0x5B9CCA4F, 0x682E6FF3,
    0x748F82EE, 0x78A5636F, 0x84C87814, 0x8CC70208, 0x90BEFFFA, 0xA4506CEB, 0xBEF9A3F7, 0xC67178F2};
static const uint32_t SHA_ADJ = 0xC9DC06A7, SIGMA0_ADJ = 0x059C0B80, SIGMA1_ADJ = 0x000B92C0;

static const uint32_t CS64_COEF[14][2] = {
    {0xE82E91B1, 0xB32700D0}, {0x44DE24C6, 0x88DFF51D}, {0x3BEB65BC, 0x29514038}, {0xC89C5933, 0xB328CBDF},
    {0x8D1EC211, 0xD405B4D5}, {0x314EF5D5, 0x26E55F3C}, {0xE92491B1, 0x607801C6}, {0xF0A5B9D5, 0x82B2C1FB},
    {0x06064CF3, 0xFA51A3DA}, {0xDA79FA60, 0x207CC464}, {0xBED20560, 0x3C3C74F3}, {0x89F9C9F8, 0xD2D14B61},
    {0x35FA38C6, 0xBB04A2C1}, {0xCB49E3C6, 0xC5626167}};
static const uint32_t CS64_FACTOR = 0x82893933, CS64_ADJ0 = 0xF2F90B1A, CS64_ADJ1 = 0x0B1A0000;

static inline uint32_t rotr(uint32_t v, int n) { return (v >> n) | (v << (32 - n)); }
static inline uint32_t rol16(uint32_t v) { return (v << 16) | (v >> 16); }
static inline uint32_t sig0(uint32_t v) { return rotr(v, 7) ^ rotr(v, 18) ^ (v >> 3); }
static inline uint32_t sig1(uint32_t v) { return rotr(v, 17) ^ rotr(v, 19) ^ (v >> 10); }

static void expand(uint32_t *w, int first) {
  for (int i = first; i < 64; i++) w[i] = sig1(w[i - 2]) + w[i - 7] + sig0(w[i - 15]) + w[i - 16];
}

// SHA-256 rounds from round `first` (14: resuming inside the first block, with its own constants).
static void rounds(const uint32_t *in, const uint32_t *w, int first, uint32_t *out) {
  uint32_t a = in[0], b = in[1], c = in[2], d = in[3], e = in[4], f = in[5], g = in[6], h = in[7];
  for (int i = first; i < 64; i++) {
    uint32_t k = (first == 14 && i == 14) ? SHA_ADJ : K[i];
    uint32_t t1 = h + (rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25)) + (g ^ (e & (f ^ g))) + k + w[i];
    uint32_t t2 = (rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22)) + ((a & b) | (c & (a | b)));
    h = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
  }
  out[0] = a; out[1] = b; out[2] = c; out[3] = d; out[4] = e; out[5] = f; out[6] = g; out[7] = h;
}

static void shaInit(const uint8_t *d, uint32_t *state) {
  uint32_t w[64] = {0};
  w[14] = ((uint32_t)d[0] << 16) | ((uint32_t)d[1] << 8) | d[2];
  w[15] = ((uint32_t)d[3] << 24) | ((uint32_t)d[4] << 16) | ((uint32_t)d[5] << 8) | d[6];
  for (int i = 16; i < 30; i++) {
    uint32_t v = SHA_SCHEDULE[i - 16];
    if (i - 2 >= 14) v += (i == 16) ? (sig1(w[i - 2]) ^ SIGMA1_ADJ) : sig1(w[i - 2]);
    if (i - 7 >= 14) v += w[i - 7];
    if (i - 15 >= 14) v += (i == 29) ? (sig0(w[i - 15]) ^ SIGMA0_ADJ) : sig0(w[i - 15]);
    w[i] = v;
  }
  w[30] = sig1(w[28]) + w[23] + sig0(w[15]) + w[14] + SHA_ADJ - K[14];
  expand(w, 31);
  uint32_t work[8];
  rounds(SHA_STATE, w, 14, work);
  for (int i = 0; i < 8; i++) state[i] = SHA_INITIAL[i] + work[i];
}

// data: at least 7 bytes, at most 120.
static void shaDigest(const uint8_t *data, size_t len, uint8_t *digest) {
  uint32_t st[8];
  shaInit(data, st);
  size_t total = 57 + len;
  uint8_t pad[192] = {0};
  size_t n = len - 7;
  memcpy(pad, data + 7, n);
  pad[n] = 0x80;
  size_t zeros = (size_t)(((55 - (long)total) % 64 + 64) % 64);
  size_t plen = n + 1 + zeros + 8;
  uint64_t bits = (uint64_t)total * 8;
  for (int i = 0; i < 8; i++) pad[plen - 1 - i] = (uint8_t)(bits >> (8 * i));
  for (size_t off = 0; off < plen; off += 64) {
    uint32_t w[64];
    for (int i = 0; i < 16; i++)
      w[i] = ((uint32_t)pad[off + 4 * i] << 24) | ((uint32_t)pad[off + 4 * i + 1] << 16) |
             ((uint32_t)pad[off + 4 * i + 2] << 8) | pad[off + 4 * i + 3];
    expand(w, 16);
    uint32_t work[8];
    rounds(st, w, 0, work);
    for (int i = 0; i < 8; i++) st[i] += work[i];
  }
  for (int i = 0; i < 8; i++) {
    digest[4 * i] = st[i] >> 24;
    digest[4 * i + 1] = st[i] >> 16;
    digest[4 * i + 2] = st[i] >> 8;
    digest[4 * i + 3] = st[i];
  }
}

static void cs64(const uint8_t *data, size_t len, const uint8_t *digest, uint32_t &r0, uint32_t &r1) {
  uint32_t keyA = (digest[0] | digest[1] << 8 | digest[2] << 16 | (uint32_t)digest[3] << 24) | 1;
  uint32_t keyB = (digest[4] | digest[5] << 8 | digest[6] << 16 | (uint32_t)digest[7] << 24) | 1;
  uint32_t fac[2] = {keyA * CS64_FACTOR, keyB * CS64_FACTOR};
  // Words of "\0" + data, little endian, zero padded to an even count.
  uint8_t buf[136] = {0};
  buf[0] = 0;
  memcpy(buf + 1, data, len);
  size_t nw = (len + 1 + 3) / 4;
  if (nw % 2) nw++;
  uint32_t terms[14 + 34], offs[14 + 34];
  size_t nt = 0;
  for (int i = 0; i < 14; i++, nt++) {
    terms[nt] = CS64_COEF[i][0] * fac[i % 2];
    offs[nt] = CS64_COEF[i][1];
  }
  for (size_t i = 0; i < nw; i++, nt++) {
    uint32_t word = buf[4 * i] | buf[4 * i + 1] << 8 | buf[4 * i + 2] << 16 | (uint32_t)buf[4 * i + 3] << 24;
    uint32_t term = word * (i % 2 == 0 ? keyA : keyB);
    uint32_t off = rol16(word) * (i % 2 == 0 ? 0xEF0569FB : 0xC31713DB);
    if (i == 0) {
      term += CS64_ADJ0 * fac[0];
      off += CS64_ADJ1;
    }
    terms[nt] = term;
    offs[nt] = off;
  }
  uint32_t swapAcc = 0, swapLast = 0, state = 0, acc = 0;
  for (size_t i = 0; i < nt; i += 2) {
    uint32_t x = terms[i], y = terms[i + 1];
    uint32_t t = rol16(offs[i] + x);
    uint32_t q = t * 0x76F50F34;
    swapAcc += rol16(q) * 0xC3EFEA97 + q;
    t = rol16(offs[i + 1] + y);
    q = t * 0x1881CE3C;
    swapLast = rol16(q) * 0x35BD1EC9 + q;
    swapAcc += swapLast;

    state = state * keyA + x;
    state = rol16(state) * 0xCF98B111;
    state = rol16(state) * 0x87085B9F;
    state = rol16(state) * 0x12CEB96D;
    state = rol16(state) * 0x257E1D83;
    acc += state;
    t = state * keyB + y;
    t = rol16(t) * 0xA27416F5;
    t = rol16(t) * 0xD38396FF;
    state = rol16(rol16(t) * 0x7C932B89) * 0xBFA49F69;
    acc += state;
  }
  r0 = swapLast ^ state;
  r1 = swapAcc ^ acc;
}

// unixTime: seconds (UTC). out: at least 82 bytes ("<16 hex>-<64 hex>").
static void make(uint64_t unixTime, char *out) {
  uint64_t t = unixTime + 11644473600ULL;
  t -= t % 300;
  char data[80];
  int len = snprintf(data, sizeof data, "%llu%s", (unsigned long long)(t * 10000000ULL), CLIENT_TOKEN);
  uint8_t dg[32];
  shaDigest((const uint8_t *)data, len, dg);
  uint32_t a, b;
  cs64((const uint8_t *)data, len, dg, a, b);
  uint8_t cs[8] = {(uint8_t)a, (uint8_t)(a >> 8), (uint8_t)(a >> 16), (uint8_t)(a >> 24),
                   (uint8_t)b, (uint8_t)(b >> 8), (uint8_t)(b >> 16), (uint8_t)(b >> 24)};
  char *p = out;
  for (int i = 0; i < 8; i++) p += sprintf(p, "%02X", cs[i]);
  *p++ = '-';
  for (int i = 0; i < 32; i++) p += sprintf(p, "%02X", dg[i]);
}

}  // namespace edgetoken
