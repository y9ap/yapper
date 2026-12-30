#define NOMINMAX
#include <windows.h>
#include "train.h"
#include <algorithm>
#include <barrier>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <thread>

namespace fs = std::filesystem;
constexpr size_t FT_B = 768 * HL, OUT_W = FT_B + HL, OUT_B = OUT_W + BUCKETS * 2 * HL, PARAMS = OUT_B + BUCKETS;
constexpr size_t BLOCK = 256;

struct Mapped {
    HANDLE file = INVALID_HANDLE_VALUE, map = nullptr; const Packed* p = nullptr; size_t n = 0;
    explicit Mapped(const std::string& path) {
        file = CreateFileA(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, FILE_FLAG_RANDOM_ACCESS, nullptr);
        LARGE_INTEGER s; if (file == INVALID_HANDLE_VALUE || !GetFileSizeEx(file, &s) || s.QuadPart < (LONGLONG)(BLOCK * sizeof(Packed))) return;
        map = CreateFileMappingA(file, nullptr, PAGE_READONLY, 0, 0, nullptr);
        if (map) p = (const Packed*)MapViewOfFile(map, FILE_MAP_READ, 0, 0, 0);
        if (p) n = size_t(s.QuadPart) / sizeof(Packed);
    }
    ~Mapped() { if (p) UnmapViewOfFile(p); if (map) CloseHandle(map); if (file != INVALID_HANDLE_VALUE) CloseHandle(file); }
    Mapped(const Mapped&) = delete;
};

struct Floats {
    float* p; explicit Floats(size_t n) : p((float*)_aligned_malloc(n * 4, 64)) { memset(p, 0, n * 4); }
    ~Floats() { _aligned_free(p); } Floats(const Floats&) = delete;
};

static double forwardBackward(const float* w, float* g, const Packed& k, float wdl) {
    int f[2][32], n = 0; u64 o = k.occ; int kings[2] = {0, 0}, sq[32], pc[32];
    while (o && n < 32) { sq[n] = popLsb(o); pc[n] = k.pieces[n / 2] >> (n & 1) * 4 & 15; if (pc[n] % 6 == KING) kings[pc[n] / 6] = sq[n]; n++; }
    for (int c = 0; c < 2; c++) for (int i = 0; i < n; i++) f[c][i] = feature(c, pc[i], sq[i], fileOf(kings[c]) > 3);
    alignas(64) float a[2][HL]; const int b = bucketOf(n); const float* ow = w + OUT_W + b * 2 * HL; __m256 sum = _mm256_setzero_ps();
    const __m256 zero = sum, one = _mm256_set1_ps(1);
    for (int c = 0; c < 2; c++) for (int j = 0; j < HL; j += 32) {
        __m256 r[4]; for (int q = 0; q < 4; q++) r[q] = _mm256_load_ps(w + FT_B + j + q * 8);
        for (int i = 0; i < n; i++) { const float* row = w + size_t(f[c][i]) * HL + j; for (int q = 0; q < 4; q++) r[q] = _mm256_add_ps(r[q], _mm256_load_ps(row + q * 8)); }
        for (int q = 0; q < 4; q++) {
            _mm256_store_ps(a[c] + j + q * 8, r[q]); __m256 x = _mm256_min_ps(_mm256_max_ps(r[q], zero), one);
            sum = _mm256_fmadd_ps(_mm256_mul_ps(x, x), _mm256_loadu_ps(ow + c * HL + j + q * 8), sum);
        }
    }
    alignas(32) float t[8]; _mm256_store_ps(t, sum); float out = w[OUT_B + b]; for (float x : t) out += x;
    const float pred = 1 / (1 + std::exp(-out)), target = wdl * k.result / 2.f + (1 - wdl) / (1 + std::exp(-k.score / float(SCALE))), diff = pred - target;
    if (g) {
        const float d = 2 * diff * pred * (1 - pred); const __m256 dv = _mm256_set1_ps(d), d2 = _mm256_set1_ps(2 * d);
        g[OUT_B + b] += d; float* og = g + OUT_W + b * 2 * HL;
        for (int c = 0; c < 2; c++) for (int j = 0; j < HL; j += 32) {
            __m256 e[4];
            for (int q = 0; q < 4; q++) {
                const int at = c * HL + j + q * 8; __m256 v = _mm256_load_ps(a[c] + j + q * 8), x = _mm256_min_ps(_mm256_max_ps(v, zero), one);
                _mm256_storeu_ps(og + at, _mm256_fmadd_ps(dv, _mm256_mul_ps(x, x), _mm256_loadu_ps(og + at)));
                __m256 live = _mm256_and_ps(_mm256_cmp_ps(v, zero, _CMP_GT_OQ), _mm256_cmp_ps(v, one, _CMP_LT_OQ));
                e[q] = _mm256_and_ps(live, _mm256_mul_ps(_mm256_mul_ps(d2, x), _mm256_loadu_ps(ow + at)));
                float* bg = g + FT_B + j + q * 8; _mm256_store_ps(bg, _mm256_add_ps(_mm256_load_ps(bg), e[q]));
            }
            for (int i = 0; i < n; i++) { float* row = g + size_t(f[c][i]) * HL + j; for (int q = 0; q < 4; q++) _mm256_store_ps(row + q * 8, _mm256_add_ps(_mm256_load_ps(row + q * 8), e[q])); }
        }
    }
    return double(diff) * diff;
}

static void quantise(const float* w, Net& n) {
    auto q = [](float x, int s) { return i16(std::clamp(std::lround(x * s), -32000L, 32000L)); };
    for (size_t i = 0; i < FT_B; i++) n.ft[0][i] = q(w[i], QA);
    for (int i = 0; i < HL; i++) n.ftBias[i] = q(w[FT_B + i], QA);
    for (int i = 0; i < BUCKETS * 2 * HL; i++) n.out[0][i] = q(w[OUT_W + i], QB);
    for (int i = 0; i < BUCKETS; i++) n.outBias[i] = (i32)std::lround(w[OUT_B + i] * QA * QB);
}

bool train(const TrainOptions& o) {
    std::vector<std::unique_ptr<Mapped>> files; std::vector<std::pair<int, size_t>> blocks, held;
    for (auto& path : o.data) {
        files.push_back(std::make_unique<Mapped>(path)); const size_t nb = files.back()->n / BLOCK;
        for (size_t b = 0; b < nb; b++) (b % 100 == 99 ? held : blocks).push_back({int(files.size()) - 1, b});
    }
    if (blocks.empty()) { printf("no training data\n"); return false; }
    const size_t total = blocks.size() * BLOCK, chunkBlocks = std::min<size_t>(blocks.size(), (4u << 20) / BLOCK), chunk = chunkBlocks * BLOCK;
    const u64 steps = std::max<u64>(1, u64(o.passes * total / o.batch)); const int T = o.threads;
    Floats w(PARAMS), m(PARAMS), v(PARAMS); std::vector<std::unique_ptr<Floats>> grads; for (int i = 0; i < T; i++) grads.push_back(std::make_unique<Floats>(PARAMS));
    Rng rng(GetTickCount64()); bool resumed = false;
    if (o.resume) { std::ifstream in(o.checkpoint, std::ios::binary); resumed = in && in.read((char*)w.p, PARAMS * 4); }
    if (!resumed) {
        auto u = [&](float r) { return (float(rng.next() >> 40) / float(1 << 24) * 2 - 1) * r; };
        for (size_t i = 0; i < FT_B; i++) w.p[i] = u(.08f);
        for (size_t i = OUT_W; i < OUT_B; i++) w.p[i] = u(.06f);
    }
    auto check = [&] { double s = 0; size_t c = 0; for (size_t i = 0; i < held.size() && c < 400000; i++) for (size_t j = 0; j < BLOCK; j++, c++) s += forwardBackward(w.p, nullptr, files[held[i].first]->p[held[i].second * BLOCK + j], (float)o.wdl); return c ? s / c : 0; };
    printf("training on %zu positions, %llu steps, %d threads, %s\n", total, steps, T, resumed ? "continuing the last network" : "fresh network"); fflush(stdout);
    auto buf = std::make_unique<Packed[]>(chunk); size_t at = chunk; std::vector<double> loss(T); double seen = 0, lossSum = 0; u64 step = 0; bool done = false;
    float lr = 0, c1 = 0, c2 = 0; auto t0 = std::chrono::steady_clock::now(), shown = t0;
    auto prepare = [&]() noexcept {
        if (step) for (double& l : loss) { lossSum += l; l = 0; }
        if (step) seen += o.batch;
        auto now = std::chrono::steady_clock::now();
        if (now - shown > std::chrono::seconds(15)) { shown = now; printf("step %llu / %llu, loss %.6f, %.2fM positions per second\n", step, steps, lossSum / seen, step * double(o.batch) / std::chrono::duration<double>(now - t0).count() / 1e6); fflush(stdout); lossSum = seen = 0; }
        if (step == steps) { done = true; return; }
        if (at + o.batch > chunk) {
            for (size_t i = 0; i < chunkBlocks; i++) { std::swap(blocks[i], blocks[i + rng.below(blocks.size() - i)]); memcpy(&buf[i * BLOCK], files[blocks[i].first]->p + blocks[i].second * BLOCK, BLOCK * sizeof(Packed)); }
            for (size_t i = chunk - 1; i; i--) std::swap(buf[i], buf[rng.below(i + 1)]);
            at = 0;
        }
        const double x = double(step) / steps; lr = float(o.lrEnd + (o.lr - o.lrEnd) * .5 * (1 + std::cos(3.14159265 * x))); step++;
        if (step < 200) lr *= step / 200.f;
        c1 = 1 / (1 - std::pow(.9f, (float)step)); c2 = 1 / (1 - std::pow(.999f, (float)step));
        at += o.batch;
    };
    if ((size_t)o.batch > chunk) { printf("not enough data for one batch\n"); return false; }
    std::barrier start(T, prepare); std::barrier mid(T); std::vector<std::thread> pool;
    for (int t = 0; t < T; t++) pool.emplace_back([&, t] {
        while (true) {
            start.arrive_and_wait(); if (done) return;
            float* g = grads[t]->p; memset(g, 0, PARAMS * 4); const Packed* b = &buf[at - o.batch]; double l = 0;
            for (int i = int(i64(o.batch) * t / T), e = int(i64(o.batch) * (t + 1) / T); i < e; i++) l += forwardBackward(w.p, g, b[i], (float)o.wdl);
            loss[t] = l; mid.arrive_and_wait();
            const size_t lo = PARAMS * t / T / 8 * 8, hi = t == T - 1 ? PARAMS : PARAMS * (t + 1) / T / 8 * 8; const float s = 1.f / o.batch;
            for (size_t i = lo; i < hi; i += 8) {
                __m256 x = _mm256_load_ps(grads[0]->p + i); for (int k = 1; k < T; k++) x = _mm256_add_ps(x, _mm256_load_ps(grads[k]->p + i));
                x = _mm256_mul_ps(x, _mm256_set1_ps(s));
                __m256 mm = _mm256_fmadd_ps(_mm256_set1_ps(.1f), x, _mm256_mul_ps(_mm256_set1_ps(.9f), _mm256_load_ps(m.p + i)));
                __m256 vv = _mm256_fmadd_ps(_mm256_set1_ps(.001f), _mm256_mul_ps(x, x), _mm256_mul_ps(_mm256_set1_ps(.999f), _mm256_load_ps(v.p + i)));
                _mm256_store_ps(m.p + i, mm); _mm256_store_ps(v.p + i, vv);
                __m256 dn = _mm256_add_ps(_mm256_sqrt_ps(_mm256_mul_ps(vv, _mm256_set1_ps(c2))), _mm256_set1_ps(1e-8f));
                __m256 nw = _mm256_sub_ps(_mm256_load_ps(w.p + i), _mm256_div_ps(_mm256_mul_ps(_mm256_set1_ps(lr * c1), mm), dn));
                if (i < OUT_B) nw = _mm256_min_ps(_mm256_max_ps(nw, _mm256_set1_ps(-1.98f)), _mm256_set1_ps(1.98f));
                _mm256_store_ps(w.p + i, nw);
            }
        }
    });
    for (auto& t : pool) t.join();
    printf("trained in %.0f seconds, held out loss %.6f\n", std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count(), check()); fflush(stdout);
    std::ofstream(o.checkpoint, std::ios::binary).write((const char*)w.p, PARAMS * 4);
    auto n = std::make_unique<Net>(); quantise(w.p, *n); return n->save(o.out);
}

void trainLoop(const LoopOptions& o) {
    fs::create_directories(o.dir); const auto end = std::chrono::steady_clock::now() + std::chrono::duration<double>(o.hours * 3600);
    auto best = std::make_unique<Net>(); bool have = best->load(o.live); int gen = 0; while (fs::exists(o.dir + "/gen" + std::to_string(gen) + ".done")) gen++;
    while (std::chrono::steady_clock::now() < end && !fs::exists(o.dir + "/stop")) {
        const std::string id = o.dir + "/gen" + std::to_string(gen), data = id + ".data"; const u64 already = fs::exists(data) ? fs::file_size(data) / sizeof(Packed) : 0;
        printf("generation %d, teacher is %s\n", gen, have ? "the current network" : "the hand written eval"); fflush(stdout);
        if (already < o.positions) generate(have ? best.get() : nullptr, {data, o.positions - already, o.nodes, GetTickCount64(), o.threads});
        TrainOptions t; u64 sum = 0;
        for (int g = gen; g >= 0 && (sum < o.window || g == gen); g--) { std::string p = o.dir + "/gen" + std::to_string(g) + ".data"; if (fs::exists(p) && (g || gen < 3)) { t.data.push_back(p); sum += fs::file_size(p) / sizeof(Packed); } }
        t.out = id + ".nnue"; t.checkpoint = o.dir + "/weights.bin"; t.threads = o.threads; t.passes = std::clamp(3.0e8 / std::max<u64>(1, sum), 6.0, 40.0);
        if (!train(t)) return;
        auto next = std::make_unique<Net>(); if (!next->load(t.out)) return;
        MatchScore m = match(next.get(), have ? best.get() : nullptr, o.games, o.nodes, o.threads, gen + 1); const bool keep = m.elo() > 0;
        printf("generation %d: %d wins %d draws %d losses, %+.0f elo (+/- %.0f), %s\n", gen, m.wins, m.draws, m.losses, m.elo(), m.error(), keep ? "promoted" : "kept the old one"); fflush(stdout);
        if (keep) { best = std::move(next); have = true; best->save(o.live + ".tmp"); MoveFileExA((o.live + ".tmp").c_str(), o.live.c_str(), MOVEFILE_REPLACE_EXISTING); }
        std::ofstream(o.dir + "/history.jsonl", std::ios::app) << "{\"gen\":" << gen << ",\"positions\":" << sum << ",\"wins\":" << m.wins << ",\"draws\":" << m.draws << ",\"losses\":" << m.losses << ",\"elo\":" << m.elo() << ",\"error\":" << m.error() << ",\"promoted\":" << (keep ? "true" : "false") << ",\"time\":" << time(nullptr) << "}\n";
        std::ofstream(id + ".done") << "ok"; gen++;
    }
}
