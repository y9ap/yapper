#include "train.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <mutex>
#include <thread>
#include <unordered_set>

bool randomOpening(Rng& rng, Searcher& s, Position& p, std::vector<u64>& keys, std::string* moves, int limit) {
    p.setFen(START_FEN); keys.assign(1, p.key); if (moves) moves->clear();
    const int plies = 8 + int(rng.below(2)); Dirty d;
    for (int i = 0; i < plies; i++) {
        MoveList ml; p.gen(ml, false); if (!ml.n) return false;
        Move m = ml.m[rng.below(ml.n)]; if (moves) *moves += (i ? " " : "") + toUci(m);
        p.make(m, d); keys.push_back(p.key);
    }
    MoveList ml; p.gen(ml, false); if (!ml.n) return false;
    Limits l; l.softNodes = 2000; l.nodes = 20000;
    return std::abs(s.think(p, keys, l).score) <= limit;
}

static bool repeated(const std::vector<u64>& keys, const Position& p) {
    int c = 0; for (int i = (int)keys.size() - 3; i >= 0 && i >= (int)keys.size() - 1 - p.rule50; i -= 2) c += keys[i] == p.key;
    return c >= 2;
}

static Packed pack(const Position& p, int score) {
    Packed k{}; const int flip = p.stm ? 56 : 0; k.occ = p.stm ? _byteswap_uint64(p.occ()) : p.occ(); int i = 0;
    for (u64 o = k.occ; o; i++) { int pc = p.board[popLsb(o) ^ flip]; if (p.stm) pc = (pc + 6) % 12; k.pieces[i / 2] |= u8(pc << (i & 1) * 4); }
    k.score = i16(score); return k;
}

template <class Visit>
static int play(Searcher* const s[2], Position p, std::vector<u64> keys, u64 nodes, Visit visit) {
    int won = 0, lost = 0, flat = 0; Dirty d;
    for (int n = 0; n < 400; n++) {
        MoveList ml; p.gen(ml, false);
        if (!ml.n) return p.checkers ? (p.stm ? 2 : 0) : 1;
        if (p.rule50 >= 100 || p.insufficient() || repeated(keys, p)) return 1;
        Limits l; l.softNodes = nodes; l.nodes = nodes * 8;
        Result r = s[p.stm]->think(p, keys, l); const int w = p.stm ? -r.score : r.score;
        visit(p, r);
        won = w >= 1800 ? won + 1 : 0; lost = w <= -1800 ? lost + 1 : 0; flat = p.ply > 70 && std::abs(w) <= 8 ? flat + 1 : 0;
        if (std::abs(r.score) >= MATE_IN) return w > 0 ? 2 : 0;
        if (won >= 5) return 2;
        if (lost >= 5) return 0;
        if (flat >= 12) return 1;
        p.make(r.best, d); keys.push_back(p.key);
    }
    return 1;
}

u64 generate(const Net* net, const GenOptions& o) {
    FILE* f = nullptr; if (fopen_s(&f, o.out.c_str(), "ab") || !f) return 0;
    std::atomic<u64> total{0}; std::mutex mx; auto t0 = std::chrono::steady_clock::now(); auto shown = t0;
    std::vector<std::thread> pool; std::unordered_set<u64> started;
    for (int t = 0; t < o.threads; t++) pool.emplace_back([&, t] {
        Tt tt; tt.resize(8); auto s = std::make_unique<Searcher>(tt, net); Searcher* both[2] = {s.get(), s.get()};
        Rng rng(o.seed * 1000 + t + 1); std::vector<u64> keys; std::vector<Packed> game; std::vector<u8> side; Position p;
        while (total < o.positions) {
            tt.clear(); s->clear();
            if (!randomOpening(rng, *s, p, keys, nullptr, 400)) continue;
            { std::lock_guard lk(mx); if (!started.insert(p.key).second) continue; }
            game.clear(); side.clear();
            int res = play(both, p, keys, o.nodes, [&](const Position& q, const Result& r) {
                if (q.checkers || isNoisy(r.best) || std::abs(r.score) > 4000) return;
                game.push_back(pack(q, r.score)); side.push_back(q.stm);
            });
            for (size_t i = 0; i < game.size(); i++) game[i].result = u8(side[i] ? 2 - res : res);
            std::lock_guard lk(mx);
            fwrite(game.data(), sizeof(Packed), game.size(), f); total += game.size();
            auto now = std::chrono::steady_clock::now();
            if (now - shown > std::chrono::seconds(20)) {
                shown = now; double sec = std::chrono::duration<double>(now - t0).count();
                printf("generated %llu / %llu positions, %.0f per second\n", total.load(), o.positions, total / sec); fflush(stdout);
            }
        }
    });
    for (auto& t : pool) t.join();
    fclose(f); return total;
}

double MatchScore::elo() const {
    double n = wins + draws + losses, s = std::clamp((wins + draws * .5) / std::max(1.0, n), .001, .999);
    return -400 * std::log10(1 / s - 1);
}
double MatchScore::error() const {
    double n = std::max(1, wins + draws + losses), s = (wins + draws * .5) / n;
    double sd = std::sqrt((wins * (1 - s) * (1 - s) + draws * (.5 - s) * (.5 - s) + losses * s * s) / n / n);
    auto e = [](double x) { x = std::clamp(x, .001, .999); return -400 * std::log10(1 / x - 1); };
    return (e(s + 1.96 * sd) - e(s - 1.96 * sd)) / 2;
}

MatchScore match(const Net* a, const Net* b, int games, u64 nodes, int threads, u64 seed) {
    MatchScore m; std::atomic<int> next{0}; std::mutex mx; std::vector<std::thread> pool;
    for (int t = 0; t < threads; t++) pool.emplace_back([&] {
        Tt ta, tb; ta.resize(8); tb.resize(8);
        auto sa = std::make_unique<Searcher>(ta, a), sb = std::make_unique<Searcher>(tb, b); Position p; std::vector<u64> keys;
        for (int g; (g = next++) < games / 2;) {
            Rng rng(seed * 100003 + g); while (!randomOpening(rng, *sb, p, keys, nullptr, 120)) {}
            for (int side = 0; side < 2; side++) {
                ta.clear(); tb.clear(); sa->clear(); sb->clear();
                Searcher* s[2] = {side ? sb.get() : sa.get(), side ? sa.get() : sb.get()};
                int r = play(s, p, keys, nodes, [](const Position&, const Result&) {}); if (side) r = 2 - r;
                std::lock_guard lk(mx); (r == 2 ? m.wins : r == 1 ? m.draws : m.losses)++;
            }
        }
    });
    for (auto& t : pool) t.join();
    return m;
}
