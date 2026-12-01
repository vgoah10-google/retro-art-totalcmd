/* retro_gzip.cpp - minimal gzip (RFC 1951/1952) inflate for .dur support.
   Decompresses a gzip stream (deflate with fixed or dynamic Huffman codes).
   Only what .dur needs: raw gzip -> uncompressed bytes. Self-contained. */
#include <cstdint>
#include <cstring>
#include <vector>

namespace {

struct BitReader {
    const uint8_t* p; size_t n, pos = 0;
    uint64_t bitbuf = 0; int bitcnt = 0;
    BitReader(const uint8_t* d, size_t len) : p(d), n(len) {}
    uint32_t bits(int cnt) {
        while (bitcnt < cnt) {
            if (pos < n) bitbuf |= ((uint64_t)p[pos++] << bitcnt);
            bitcnt += 8;
        }
        uint32_t v = (uint32_t)(bitbuf & ((1u << cnt) - 1));
        bitbuf >>= cnt; bitcnt -= cnt;
        return v;
    }
};

struct Huff {
    int count[16] = {0};      /* number of codes of each length */
    int symbol[1 << 15] = {0};/* symbol for each code (canonical) */
    bool valid = false;
    void build(const int* lens, int n) {
        memset(count, 0, sizeof(count));
        for (int i = 0; i < n; i++) count[lens[i]]++;
        if (count[0] == n) { valid = false; return; }  /* all zero => no codes */
        int offs[16]; offs[1] = 0;
        for (int i = 1; i < 15; i++) offs[i + 1] = offs[i] + count[i];
        memset(symbol, 0, sizeof(symbol));
        for (int i = 0; i < n; i++) {
            if (lens[i]) symbol[offs[lens[i]]++] = i;
        }
        valid = true;
    }
    int decode(BitReader& br) {
        int code = 0, first = 0, index = 0;
        for (int len = 1; len <= 15; len++) {
            code |= (int)br.bits(1);
            int cnt = count[len];
            if (code - first < cnt) return symbol[index + (code - first)];
            index += cnt; first += cnt; first <<= 1; code <<= 1;
        }
        return -1;
    }
};

/* Fixed Huffman tables (RFC 1951 section 3.2.6). */
void build_fixed(Huff& lit, Huff& dist) {
    static int litLens[288], distLens[30];
    static bool done = false;
    if (!done) {
        for (int i = 0; i < 144; i++) litLens[i] = 8;
        for (int i = 144; i < 256; i++) litLens[i] = 9;
        for (int i = 256; i < 280; i++) litLens[i] = 7;
        for (int i = 280; i < 288; i++) litLens[i] = 8;
        for (int i = 0; i < 30; i++) distLens[i] = 5;
        done = true;
    }
    lit.build(litLens, 288);
    dist.build(distLens, 30);
}

const int LEN_BASE[29] = {3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258};
const int LEN_EXTRA[29] = {0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0};
const int DIST_BASE[30] = {1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577};
const int DIST_EXTRA[30] = {0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10,11,11,12,12,13,13};

/* Decode one deflate block's LZ77 symbol stream into out (and dict). */
bool inflate_block(BitReader& br, Huff& lit, Huff& dist,
                   std::vector<uint8_t>& out, std::vector<uint8_t>& dict) {
    for (;;) {
        int sym = lit.decode(br);
        if (sym < 0) return false;
        if (sym < 256) {
            out.push_back((uint8_t)sym);
            dict.push_back((uint8_t)sym);
        } else if (sym == 256) {
            return true; /* end of block */
        } else {
            sym -= 257;
            if (sym >= 29) return false;
            int len = LEN_BASE[sym] + (int)br.bits(LEN_EXTRA[sym]);
            int dsym = dist.decode(br);
            if (dsym < 0 || dsym >= 30) return false;
            int distv = DIST_BASE[dsym] + (int)br.bits(DIST_EXTRA[dsym]);
            if ((size_t)distv > dict.size()) return false;
            for (int i = 0; i < len; i++) {
                uint8_t b = dict[dict.size() - (size_t)distv];
                out.push_back(b);
                dict.push_back(b);
            }
        }
    }
}

} // namespace

/* Decompress a gzip stream. Returns true on success, fills out. */
bool retro_gzip_inflate(const uint8_t* src, size_t srcLen, std::vector<uint8_t>& out) {
    out.clear();
    if (!src || srcLen < 18) return false;
    /* gzip header: 1F 8B 08. Skip optional fields (FLG bits 4/5/6/7). */
    size_t hdr = 10;
    if (src[0] != 0x1F || src[1] != 0x8B || src[2] != 0x08) return false;
    uint8_t flg = src[3];
    if (flg & 0x04) { /* FEXTRA */ if (hdr + 2 > srcLen) return false; int xlen = src[hdr] | (src[hdr+1] << 8); hdr += 2 + xlen; }
    if (flg & 0x08) { /* FNAME */ while (hdr < srcLen && src[hdr]) hdr++; hdr++; }
    if (flg & 0x10) { /* FCOMMENT */ while (hdr < srcLen && src[hdr]) hdr++; hdr++; }
    if (flg & 0x02) { /* FHCRC */ hdr += 2; }
    if (hdr >= srcLen) return false;

    BitReader br(src + hdr, srcLen - hdr);
    Huff lit, dist;
    std::vector<uint8_t> dict;
    dict.reserve(1 << 16);

    for (;;) {
        int bfinal = (int)br.bits(1);
        int btype = (int)br.bits(2);
        if (btype == 0) { /* stored */
            br.bits((8 - br.bitcnt) & 7);
            uint32_t len = br.bits(16), nlen = br.bits(16);
            if ((len ^ 0xFFFF) != nlen) return false;
            for (uint32_t i = 0; i < len; i++) {
                uint32_t b = br.bits(8);
                out.push_back((uint8_t)b); dict.push_back((uint8_t)b);
            }
        } else if (btype == 1) { /* fixed Huffman */
            build_fixed(lit, dist);
            if (!inflate_block(br, lit, dist, out, dict)) return false;
        } else if (btype == 2) { /* dynamic Huffman */
            int hlit = (int)br.bits(5) + 257;
            int hdist = (int)br.bits(5) + 1;
            int hclen = (int)br.bits(4) + 4;
            static const int order[19] = {16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15};
            int clenLens[19] = {0};
            for (int i = 0; i < hclen; i++) clenLens[order[i]] = (int)br.bits(3);
            Huff clen; clen.build(clenLens, 19);
            int lens[288 + 30];
            int li = 0;
            while (li < hlit + hdist) {
                int sym = clen.decode(br);
                if (sym < 0) return false;
                if (sym < 16) lens[li++] = sym;
                else if (sym == 16) {
                    int rep = 3 + (int)br.bits(2);
                    if (li == 0) return false;
                    int prev = lens[li - 1];
                    while (rep-- && li < hlit + hdist) lens[li++] = prev;
                } else if (sym == 17) {
                    int rep = 3 + (int)br.bits(3);
                    while (rep-- && li < hlit + hdist) lens[li++] = 0;
                } else {
                    int rep = 11 + (int)br.bits(7);
                    while (rep-- && li < hlit + hdist) lens[li++] = 0;
                }
            }
            if (li != hlit + hdist) return false;
            lit.build(lens, hlit);
            dist.build(lens + hlit, hdist);
            if (!inflate_block(br, lit, dist, out, dict)) return false;
        } else {
            return false; /* btype == 3 reserved */
        }
        if (bfinal) break;
    }
    return true;
}
