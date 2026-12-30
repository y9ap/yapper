#include "nnue.h"
#include <cstdio>

static const char MAGIC[8] = {'Y','A','P','N','E','T','1',0};

bool Net::load(const std::string& path) {
    FILE* f = nullptr; if (fopen_s(&f, path.c_str(), "rb") || !f) return false;
    char m[8]; i32 h[2];
    bool ok = fread(m, 1, 8, f) == 8 && !memcmp(m, MAGIC, 8) && fread(h, 4, 2, f) == 2 && h[0] == HL && h[1] == BUCKETS &&
              fread(ft, sizeof ft, 1, f) == 1 && fread(ftBias, sizeof ftBias, 1, f) == 1 && fread(out, sizeof out, 1, f) == 1 && fread(outBias, sizeof outBias, 1, f) == 1;
    fclose(f); return ok;
}
bool Net::save(const std::string& path) const {
    FILE* f = nullptr; if (fopen_s(&f, path.c_str(), "wb") || !f) return false;
    i32 h[2] = {HL, BUCKETS};
    bool ok = fwrite(MAGIC, 1, 8, f) == 8 && fwrite(h, 4, 2, f) == 2 && fwrite(ft, sizeof ft, 1, f) == 1 &&
              fwrite(ftBias, sizeof ftBias, 1, f) == 1 && fwrite(out, sizeof out, 1, f) == 1 && fwrite(outBias, sizeof outBias, 1, f) == 1;
    return !fclose(f) && ok;
}

static void refresh(const Net& n, Accum& a, const Position& p, int c) {
    __m256i r[HL / 16];
    for (int i = 0; i < HL / 16; i++) r[i] = _mm256_load_si256((const __m256i*)n.ftBias + i);
    for (u64 o = p.occ(); o;) {
        int s = popLsb(o); auto w = (const __m256i*)n.ft[feature(c, p.board[s], s, a.mirror[c])];
        for (int i = 0; i < HL / 16; i++) r[i] = _mm256_add_epi16(r[i], _mm256_load_si256(w + i));
    }
    for (int i = 0; i < HL / 16; i++) _mm256_store_si256((__m256i*)a.v[c] + i, r[i]);
    a.ok[c] = true;
}

static void update(const Net& n, const Accum& prev, Accum& a, int c) {
    const Dirty& d = a.d; const __m256i *ad[2] = {}, *su[2] = {};
    for (int i = 0; i < d.nAdd; i++) ad[i] = (const __m256i*)n.ft[feature(c, d.addP[i], d.addS[i], a.mirror[c])];
    for (int i = 0; i < d.nSub; i++) su[i] = (const __m256i*)n.ft[feature(c, d.subP[i], d.subS[i], a.mirror[c])];
    auto src = (const __m256i*)prev.v[c]; auto dst = (__m256i*)a.v[c];
    for (int i = 0; i < HL / 16; i++) {
        __m256i x = _mm256_load_si256(src + i);
        for (int k = 0; k < d.nAdd; k++) x = _mm256_add_epi16(x, _mm256_load_si256(ad[k] + i));
        for (int k = 0; k < d.nSub; k++) x = _mm256_sub_epi16(x, _mm256_load_si256(su[k] + i));
        _mm256_store_si256(dst + i, x);
    }
    a.ok[c] = true;
}

int netEval(const Net& n, Accum* top, const Accum* base, const Position& p) {
    for (int c = 0; c < 2; c++) {
        if (top->ok[c]) continue;
        Accum* a = top;
        while (a > base && !a->ok[c] && a[-1].mirror[c] == a->mirror[c]) a--;
        if (!a->ok[c]) refresh(n, *top, p, c);
        else for (; a < top; a++) update(n, *a, a[1], c);
    }
    const __m256i zero = _mm256_setzero_si256(), one = _mm256_set1_epi16(QA);
    __m256i sum = zero; int b = bucketOf(popcnt(p.occ()));
    for (int s = 0; s < 2; s++) {
        auto v = (const __m256i*)top->v[p.stm ^ s]; auto w = (const __m256i*)(n.out[b] + s * HL);
        for (int i = 0; i < HL / 16; i++) {
            __m256i x = _mm256_min_epi16(_mm256_max_epi16(_mm256_load_si256(v + i), zero), one);
            sum = _mm256_add_epi32(sum, _mm256_madd_epi16(_mm256_mullo_epi16(x, _mm256_load_si256(w + i)), x));
        }
    }
    __m128i h = _mm_add_epi32(_mm256_castsi256_si128(sum), _mm256_extracti128_si256(sum, 1));
    h = _mm_hadd_epi32(h, h); h = _mm_hadd_epi32(h, h);
    return int((i64(_mm_cvtsi128_si32(h)) / QA + n.outBias[b]) * SCALE / (QA * QB));
}
