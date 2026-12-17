#include "vey_fw.h"
#include <string.h>
#include <stdlib.h>

#if defined(VEY_FW_WITH_ZLIB)
#  include <zlib.h>
#endif

/* --------------------------------------------------------------- FNV-1a */
uint64_t fw_fnv1a64(const void *data, size_t len) {
    const uint8_t *p = (const uint8_t *)data;
    uint64_t h = 0xcbf29ce484222325ULL;
    for (size_t i = 0; i < len; i++) {
        h ^= (uint64_t)p[i];
        h *= 0x100000001b3ULL;
    }
    return h;
}

/* --------------------------------------------------------------- CRC32 (IEEE) */
uint32_t fw_crc32(const void *data, size_t len) {
    const uint8_t *p = (const uint8_t *)data;
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < len; i++) {
        crc ^= p[i];
        for (int j = 0; j < 8; j++) {
            uint32_t mask = (uint32_t)-(int32_t)(crc & 1u);
            crc = (crc >> 1) ^ (0xEDB88320u & mask);
        }
    }
    return ~crc;
}

static uint32_t rol32(uint32_t v, int n) { return (v << n) | (v >> (32 - n)); }
static uint32_t ror32(uint32_t v, int n) { return (v >> n) | (v << (32 - n)); }

static uint32_t rd32be(const uint8_t *p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}
static void wr32be(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)v;
}
static uint32_t rd32le(const uint8_t *p) {
    return ((uint32_t)p[0]) | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
static void wr32le(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

/* --------------------------------------------------------------- SHA-1 */
static void sha1_block(uint32_t h[5], const uint8_t blk[64]) {
    uint32_t w[80];
    for (int i = 0; i < 16; i++) w[i] = rd32be(blk + i * 4);
    for (int i = 16; i < 80; i++) w[i] = rol32(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
    uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];
    for (int i = 0; i < 80; i++) {
        uint32_t f, k;
        if (i < 20)      { f = (b & c) | ((~b) & d); k = 0x5A827999u; }
        else if (i < 40) { f = b ^ c ^ d;            k = 0x6ED9EBA1u; }
        else if (i < 60) { f = (b & c) | (b & d) | (c & d); k = 0x8F1BBCDCu; }
        else             { f = b ^ c ^ d;            k = 0xCA62C1D6u; }
        uint32_t tmp = rol32(a, 5) + f + e + k + w[i];
        e = d; d = c; c = rol32(b, 30); b = a; a = tmp;
    }
    h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e;
}

void fw_sha1(const void *data, size_t len, uint8_t out[20]) {
    uint32_t h[5] = { 0x67452301u, 0xEFCDAB89u, 0x98BADCFEu, 0x10325476u, 0xC3D2E1F0u };
    const uint8_t *p = (const uint8_t *)data;
    size_t pos = 0;
    while (pos + 64 <= len) { sha1_block(h, p + pos); pos += 64; }
    uint8_t tail[64];
    memset(tail, 0, sizeof(tail));
    size_t rem = len - pos;
    if (rem > 0) memcpy(tail, p + pos, rem);
    tail[rem] = 0x80;
    if (rem >= 56) {
        sha1_block(h, tail);
        memset(tail, 0, sizeof(tail));
    }
    uint64_t bits = (uint64_t)len * 8ULL;
    for (int i = 0; i < 8; i++) tail[56 + i] = (uint8_t)(bits >> (56 - 8 * i));
    sha1_block(h, tail);
    for (int i = 0; i < 5; i++) wr32be(out + i * 4, h[i]);
}

/* --------------------------------------------------------------- SHA-256 */
static void sha256_block(uint32_t h[8], const uint8_t blk[64]) {
    static const uint32_t k[64] = {
        0x428a2f98u,0x71374491u,0xb5c0fbcfu,0xe9b5dba5u,0x3956c25bu,0x59f111f1u,0x923f82a4u,0xab1c5ed5u,
        0xd807aa98u,0x12835b01u,0x243185beu,0x550c7dc3u,0x72be5d74u,0x80deb1feu,0x9bdc06a7u,0xc19bf174u,
        0xe49b69c1u,0xefbe4786u,0x0fc19dc6u,0x240ca1ccu,0x2de92c6fu,0x4a7484aau,0x5cb0a9dcu,0x76f988dau,
        0x983e5152u,0xa831c66du,0xb00327c8u,0xbf597fc7u,0xc6e00bf3u,0xd5a79147u,0x06ca6351u,0x14292967u,
        0x27b70a85u,0x2e1b2138u,0x4d2c6dfcu,0x53380d13u,0x650a7354u,0x766a0abbu,0x81c2c92eu,0x92722c85u,
        0xa2bfe8a1u,0xa81a664bu,0xc24b8b70u,0xc76c51a3u,0xd192e819u,0xd6990624u,0xf40e3585u,0x106aa070u,
        0x19a4c116u,0x1e376c08u,0x2748774cu,0x34b0bcb5u,0x391c0cb3u,0x4ed8aa4au,0x5b9cca4fu,0x682e6ff3u,
        0x748f82eeu,0x78a5636fu,0x84c87814u,0x8cc70208u,0x90befffau,0xa4506cebu,0xbef9a3f7u,0xc67178f2u
    };
    uint32_t w[64];
    for (int i = 0; i < 16; i++) w[i] = rd32be(blk + i * 4);
    for (int i = 16; i < 64; i++) {
        uint32_t s0 = ror32(w[i - 15], 7) ^ ror32(w[i - 15], 18) ^ (w[i - 15] >> 3);
        uint32_t s1 = ror32(w[i - 2], 17) ^ ror32(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    uint32_t a=h[0], b=h[1], c=h[2], d=h[3], e=h[4], f=h[5], g=h[6], hh=h[7];
    for (int i = 0; i < 64; i++) {
        uint32_t S1 = ror32(e, 6) ^ ror32(e, 11) ^ ror32(e, 25);
        uint32_t ch = (e & f) ^ ((~e) & g);
        uint32_t t1 = hh + S1 + ch + k[i] + w[i];
        uint32_t S0 = ror32(a, 2) ^ ror32(a, 13) ^ ror32(a, 22);
        uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
        uint32_t t2 = S0 + maj;
        hh = g; g = f; f = e; e = d + t1;
        d = c; c = b; b = a; a = t1 + t2;
    }
    h[0]+=a; h[1]+=b; h[2]+=c; h[3]+=d; h[4]+=e; h[5]+=f; h[6]+=g; h[7]+=hh;
}

void fw_sha256(const void *data, size_t len, uint8_t out[32]) {
    uint32_t h[8] = {
        0x6a09e667u,0xbb67ae85u,0x3c6ef372u,0xa54ff53au,
        0x510e527fu,0x9b05688cu,0x1f83d9abu,0x5be0cd19u
    };
    const uint8_t *p = (const uint8_t *)data;
    size_t pos = 0;
    while (pos + 64 <= len) { sha256_block(h, p + pos); pos += 64; }
    uint8_t tail[64];
    memset(tail, 0, sizeof(tail));
    size_t rem = len - pos;
    if (rem > 0) memcpy(tail, p + pos, rem);
    tail[rem] = 0x80;
    if (rem >= 56) {
        sha256_block(h, tail);
        memset(tail, 0, sizeof(tail));
    }
    uint64_t bits = (uint64_t)len * 8ULL;
    for (int i = 0; i < 8; i++) tail[56 + i] = (uint8_t)(bits >> (56 - 8 * i));
    sha256_block(h, tail);
    for (int i = 0; i < 8; i++) wr32be(out + i * 4, h[i]);
}

void fw_hmac_sha256(const void *key, size_t key_len, const void *data, size_t data_len, uint8_t out[32]) {
    uint8_t kpad[64];
    memset(kpad, 0, sizeof(kpad));
    if (key_len > 64) {
        fw_sha256(key, key_len, kpad);
    } else if (key_len > 0 && key) {
        memcpy(kpad, key, key_len);
    }
    uint8_t ipad[64], opad[64];
    for (int i = 0; i < 64; i++) {
        ipad[i] = kpad[i] ^ 0x36u;
        opad[i] = kpad[i] ^ 0x5cu;
    }
    fw_buf b;
    fw_buf_init(&b);
    fw_buf_append(&b, ipad, 64);
    if (data_len > 0 && data) fw_buf_append(&b, data, data_len);
    uint8_t inner[32];
    fw_sha256(b.data, b.len, inner);
    fw_buf_clear(&b);
    fw_buf_append(&b, opad, 64);
    fw_buf_append(&b, inner, 32);
    fw_sha256(b.data, b.len, out);
    fw_buf_free(&b);
}

/* --------------------------------------------------------------- MD5 */
static void md5_block(uint32_t s[4], const uint8_t blk[64]) {
    static const uint32_t k[64] = {
        0xd76aa478u,0xe8c7b756u,0x242070dbu,0xc1bdceeeu,0xf57c0fafu,0x4787c62au,0xa8304613u,0xfd469501u,
        0x698098d8u,0x8b44f7afu,0xffff5bb1u,0x895cd7beu,0x6b901122u,0xfd987193u,0xa679438eu,0x49b40821u,
        0xf61e2562u,0xc040b340u,0x265e5a51u,0xe9b6c7aau,0xd62f105du,0x02441453u,0xd8a1e681u,0xe7d3fbc8u,
        0x21e1cde6u,0xc33707d6u,0xf4d50d87u,0x455a14edu,0xa9e3e905u,0xfcefa3f8u,0x676f02d9u,0x8d2a4c8au,
        0xfffa3942u,0x8771f681u,0x6d9d6122u,0xfde5380cu,0xa4beea44u,0x4bdecfa9u,0xf6bb4b60u,0xbebfbc70u,
        0x289b7ec6u,0xeaa127fau,0xd4ef3085u,0x04881d05u,0xd9d4d039u,0xe6db99e5u,0x1fa27cf8u,0xc4ac5665u,
        0xf4292244u,0x432aff97u,0xab9423a7u,0xfc93a039u,0x655b59c3u,0x8f0ccc92u,0xffeff47du,0x85845dd1u,
        0x6fa87e4fu,0xfe2ce6e0u,0xa3014314u,0x4e0811a1u,0xf7537e82u,0xbd3af235u,0x2ad7d2bbu,0xeb86d391u
    };
    static const int r[64] = {
        7,12,17,22,7,12,17,22,7,12,17,22,7,12,17,22,
        5,9,14,20,5,9,14,20,5,9,14,20,5,9,14,20,
        4,11,16,23,4,11,16,23,4,11,16,23,4,11,16,23,
        6,10,15,21,6,10,15,21,6,10,15,21,6,10,15,21
    };
    uint32_t m[16];
    for (int i = 0; i < 16; i++) m[i] = rd32le(blk + i * 4);
    uint32_t a=s[0], b=s[1], c=s[2], d=s[3];
    for (int i = 0; i < 64; i++) {
        uint32_t f, g;
        if (i < 16)      { f = (b & c) | ((~b) & d); g = (uint32_t)i; }
        else if (i < 32) { f = (d & b) | ((~d) & c); g = (uint32_t)((5*i + 1) & 15); }
        else if (i < 48) { f = b ^ c ^ d;            g = (uint32_t)((3*i + 5) & 15); }
        else             { f = c ^ (b | (~d));       g = (uint32_t)((7*i) & 15); }
        uint32_t tmp = d;
        d = c; c = b;
        b = b + rol32(a + f + k[i] + m[g], r[i]);
        a = tmp;
    }
    s[0]+=a; s[1]+=b; s[2]+=c; s[3]+=d;
}

void fw_md5(const void *data, size_t len, uint8_t out[16]) {
    uint32_t s[4] = { 0x67452301u, 0xefcdab89u, 0x98badcfeu, 0x10325476u };
    const uint8_t *p = (const uint8_t *)data;
    size_t pos = 0;
    while (pos + 64 <= len) { md5_block(s, p + pos); pos += 64; }
    uint8_t tail[64];
    memset(tail, 0, sizeof(tail));
    size_t rem = len - pos;
    if (rem > 0) memcpy(tail, p + pos, rem);
    tail[rem] = 0x80;
    if (rem >= 56) {
        md5_block(s, tail);
        memset(tail, 0, sizeof(tail));
    }
    uint64_t bits = (uint64_t)len * 8ULL;
    for (int i = 0; i < 8; i++) tail[56 + i] = (uint8_t)(bits >> (8 * i));
    md5_block(s, tail);
    for (int i = 0; i < 4; i++) wr32le(out + i * 4, s[i]);
}

/* --------------------------------------------------------------- Base64 / Hex */
bool fw_base64_encode(fw_buf *out, const uint8_t *data, size_t len, bool url_safe, bool pad) {
    static const char std_tbl[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    static const char url_tbl[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    const char *tbl = url_safe ? url_tbl : std_tbl;
    if (!out) return false;
    for (size_t i = 0; i < len; i += 3) {
        uint32_t b0 = data[i];
        uint32_t b1 = (i + 1 < len) ? data[i + 1] : 0;
        uint32_t b2 = (i + 2 < len) ? data[i + 2] : 0;
        uint32_t v = (b0 << 16) | (b1 << 8) | b2;
        if (!fw_buf_putc(out, tbl[(v >> 18) & 63])) return false;
        if (!fw_buf_putc(out, tbl[(v >> 12) & 63])) return false;
        if (i + 1 < len) {
            if (!fw_buf_putc(out, tbl[(v >> 6) & 63])) return false;
        } else if (pad) {
            if (!fw_buf_putc(out, '=')) return false;
        }
        if (i + 2 < len) {
            if (!fw_buf_putc(out, tbl[v & 63])) return false;
        } else if (pad) {
            if (!fw_buf_putc(out, '=')) return false;
        }
    }
    return true;
}

static int b64_val(unsigned char c) {
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '+' || c == '-') return 62;
    if (c == '/' || c == '_') return 63;
    return -1;
}

bool fw_base64_decode(fw_buf *out, const char *s, size_t len) {
    if (!out || (!s && len > 0)) return false;
    uint32_t buf = 0;
    int bits = 0;
    for (size_t i = 0; i < len; i++) {
        unsigned char c = (unsigned char)s[i];
        if (c == '=' || c == ' ' || c == '\r' || c == '\n' || c == '\t') continue;
        int v = b64_val(c);
        if (v < 0) return false;
        buf = (buf << 6) | (uint32_t)v;
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            if (!fw_buf_putc(out, (char)((buf >> bits) & 0xFFu))) return false;
        }
    }
    return true;
}

void fw_hex_encode(fw_buf *out, const uint8_t *data, size_t len, bool upper) {
    static const char lo[] = "0123456789abcdef";
    static const char hi[] = "0123456789ABCDEF";
    const char *t = upper ? hi : lo;
    if (!out) return;
    for (size_t i = 0; i < len; i++) {
        fw_buf_putc(out, t[(data[i] >> 4) & 15]);
        fw_buf_putc(out, t[data[i] & 15]);
    }
}

static int hex_nibble(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

bool fw_hex_decode(fw_buf *out, const char *s, size_t len) {
    if (!out || !s || (len & 1u)) return false;
    for (size_t i = 0; i < len; i += 2) {
        int a = hex_nibble(s[i]);
        int b = hex_nibble(s[i + 1]);
        if (a < 0 || b < 0) return false;
        if (!fw_buf_putc(out, (char)((a << 4) | b))) return false;
    }
    return true;
}

/* --------------------------------------------------------------- zlib inflate */
fw_status fw_zlib_inflate(const uint8_t *in, size_t in_len, bool raw_deflate, size_t max_out, fw_buf *out) {
#if !defined(VEY_FW_WITH_ZLIB)
    (void)in; (void)in_len; (void)raw_deflate; (void)max_out; (void)out;
    return FW_ERR_UNSUPPORTED;
#else
    if (!in || !out) return FW_ERR_INVALID;
    if (max_out == 0) max_out = 4 * 1024 * 1024;
    z_stream zs;
    memset(&zs, 0, sizeof(zs));
    zs.next_in = (Bytef *)in;
    zs.avail_in = (uInt)in_len;
    int wbits = raw_deflate ? -MAX_WBITS : MAX_WBITS;
    if (inflateInit2(&zs, wbits) != Z_OK) return FW_ERR_PARSE;

    uint8_t chunk[16384];
    fw_status st = FW_OK;
    for (;;) {
        zs.next_out = chunk;
        zs.avail_out = sizeof(chunk);
        int rc = inflate(&zs, Z_NO_FLUSH);
        size_t have = sizeof(chunk) - zs.avail_out;
        if (have > 0) {
            if (out->len + have > max_out) { st = FW_ERR_TOO_LARGE; break; }
            if (!fw_buf_append(out, chunk, have)) { st = FW_ERR_OOM; break; }
        }
        if (rc == Z_STREAM_END) { st = FW_OK; break; }
        if (rc != Z_OK) { st = FW_ERR_PARSE; break; }
    }
    inflateEnd(&zs);
    return st;
#endif
}
