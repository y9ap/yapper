#include "search.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

static int LMR[2][64][64];
static const bool lmrReady = [] {
    for (int d = 1; d < 64; d++) for (int m = 1; m < 64; m++) {
        LMR[0][d][m] = int(1024 * (0.20 + std::log(d) * std::log(m) / 3.35));
        LMR[1][d][m] = int(1024 * (0.80 + std::log(d) * std::log(m) / 2.25));
    }
    return true;
}();

void Tt::resize(size_t mb) { n = std::max<size_t>(1, mb) * 1024 * 1024 / sizeof(TtCluster); t.reset(); t.reset(new TtCluster[n]); clear(); }
void Tt::clear() { memset((void*)t.get(), 0, n * sizeof(TtCluster)); age = 0; }
TtEntry* Tt::probe(u64 k, bool& hit) {
    TtCluster& c = t[__umulh(k, n)]; u16 k16 = u16(k); TtEntry* worst = &c.e[0]; int low = 1 << 20;
    for (auto& e : c.e) {
        if (e.key == k16 && (e.info & 3)) { hit = true; return &e; }
        int v = (e.info & 3) ? e.depth - 4 * ((age - (e.info >> 3)) & 31) : -1000;
        if (v < low) low = v, worst = &e;
    }
    hit = false; return worst;
}
void Tt::store(TtEntry* e, u64 k, Move m, int score, int eval, int depth, u8 bound, bool pv) {
    u16 k16 = u16(k); bool same = e->key == k16;
    if (m || !same) e->move = m;
    if (bound == B_EXACT || !same || depth + 4 + 2 * pv > e->depth || (e->info >> 3) != age) {
        e->key = k16; e->score = i16(score); e->eval = i16(eval); e->depth = u8(depth); e->info = u8(bound | (pv ? 4 : 0) | age << 3);
    }
}
int Tt::full() const { int c = 0; for (int i = 0; i < 333; i++) for (auto& e : t[i].e) c += (e.info & 3) && (e.info >> 3) == age; return c; }

static int toTt(int s, int ply) { return s >= MATE_IN ? s + ply : s <= -MATE_IN ? s - ply : s; }
static int fromTt(int s, int ply) { return s >= MATE_IN ? s - ply : s <= -MATE_IN ? s + ply : s; }
static void bump(i16& h, int b) { b = std::clamp(b, -16384, 16384); h += i16(b - h * std::abs(b) / 16384); }

void Searcher::clear() {
    memset(hist, 0, sizeof hist); memset(capHist, 0, sizeof capHist); memset(corr, 0, sizeof corr); memset(cont, 0, sizeof cont);
}

int Searcher::evaluate(const Position& p, int ply) {
    int v = net ? netEval(*net, &acc[ply], acc, p) : markEval(p);
    return std::clamp(v, -MATE_IN + 1, MATE_IN - 1);
}
int Searcher::staticEval(const Position& p) {
    for (int c = 0; c < 2; c++) { acc[0].ok[c] = false; acc[0].mirror[c] = fileOf(p.kingSq(c)) > 3; }
    return evaluate(p, 0);
}
int Searcher::correction(const Position& p) const {
    return (2 * corr[0][p.stm][p.pawnKey & 16383] + corr[1][p.stm][p.npKey[0] & 16383] + corr[2][p.stm][p.npKey[1] & 16383]) / 256;
}
bool Searcher::drawn(const Position& p) const {
    if (p.insufficient()) return true;
    if (p.rule50 >= 100) {
        if (!p.checkers) return true;
        MoveList ml; p.gen(ml, false); return ml.n > 0;
    }
    int n = (int)keys.size() - 1;
    for (int i = 4; i <= p.rule50 && i <= n; i += 2) if (keys[n - i] == p.key) return true;
    return false;
}
bool Searcher::timeUp() {
    if (stop->load(std::memory_order_relaxed)) return true;
    u64 n = nodes.load(std::memory_order_relaxed);
    if (hardNodes && n >= hardNodes) { stop->store(true); return true; }
    if (main && hardMs && !(n & 1023) && std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count() >= hardMs) { stop->store(true); return true; }
    return false;
}

void Searcher::push(const Position& p, Position& q, Move m, int ply) {
    q = p; Accum& a = acc[ply + 1];
    stack[ply + 4].move = m; stack[ply + 4].cont = m ? &cont[p.board[from(m)]][to(m)][0][0] : &cont[12][0][0][0];
    if (m) q.make(m, a.d); else { q.makeNull(); a.d.nAdd = a.d.nSub = 0; }
    for (int c = 0; c < 2; c++) { a.ok[c] = false; a.mirror[c] = fileOf(q.kingSq(c)) > 3; }
    tt.prefetch(q.key); keys.push_back(q.key);
    nodes.store(nodes.load(std::memory_order_relaxed) + 1, std::memory_order_relaxed);
}

int Searcher::qsearch(const Position& p, int ply, int alpha, int beta) {
    if (timeUp()) return 0;
    pvLen[ply] = 0; selDepth = std::max(selDepth, ply);
    if (drawn(p)) return 0;
    if (ply >= MAX_PLY - 1) return p.checkers ? 0 : evaluate(p, ply);
    const bool pvNode = beta - alpha > 1;
    bool hit; TtEntry* e = tt.probe(p.key, hit); TtEntry tte = *e;
    int ts = hit ? fromTt(tte.score, ply) : 0; u8 tb = hit ? tte.info & 3 : B_NONE;
    if (hit && !pvNode && (tb == B_EXACT || (tb == B_LOWER && ts >= beta) || (tb == B_UPPER && ts <= alpha))) return ts;

    int best = -INF, raw = NO_EVAL, a0 = alpha; const bool inCheck = p.checkers != 0;
    if (!inCheck) {
        raw = hit && tte.eval != NO_EVAL ? tte.eval : evaluate(p, ply);
        best = std::clamp(raw * (200 - p.rule50) / 200 + correction(p), -MATE_IN + 1, MATE_IN - 1);
        if (hit && ((tb & B_LOWER && ts > best) || (tb & B_UPPER && ts < best)) && std::abs(ts) < MATE_IN) best = ts;
        if (best >= beta) { if (!hit) tt.store(e, p.key, 0, toTt(best, ply), raw, 0, B_LOWER, false); return best; }
        alpha = std::max(alpha, best);
    }
    const int fut = best + 150;
    MoveList ml; p.gen(ml, !inCheck);
    if (inCheck && !ml.n) return ply - MATE;
    int sc[256];
    for (int i = 0; i < ml.n; i++) {
        Move m = ml.m[i]; int f = from(m), t = to(m);
        if (hit && m == tte.move) sc[i] = 1 << 28;
        else if (isNoisy(m)) { int v = flagOf(m) == EN_PASSANT ? 0 : isCapture(m) ? p.board[t] % 6 : 6; sc[i] = (1 << 20) + (v % 6) * 16384 + capHist[p.board[f]][t][v] / 2; }
        else sc[i] = hist[p.stm][m & 4095];
    }
    Move bm = 0; Position q;
    for (int i = 0; i < ml.n; i++) {
        int b = i; for (int j = i + 1; j < ml.n; j++) if (sc[j] > sc[b]) b = j;
        std::swap(sc[i], sc[b]); std::swap(ml.m[i], ml.m[b]); Move m = ml.m[i];
        if (best > -MATE_IN) {
            if (inCheck && !isNoisy(m)) break;
            if (!inCheck) {
                if (fut <= alpha && !p.see(m, 1)) { best = std::max(best, fut); continue; }
                if (!p.see(m, 0)) continue;
            }
        }
        push(p, q, m, ply); int s = -qsearch(q, ply + 1, -beta, -alpha); keys.pop_back();
        if (stop->load(std::memory_order_relaxed)) return 0;
        if (s > best) {
            best = s;
            if (s > alpha) {
                bm = m; alpha = s;
                if (pvNode) { pv[ply][0] = m; memcpy(pv[ply] + 1, pv[ply + 1], pvLen[ply + 1] * sizeof(Move)); pvLen[ply] = pvLen[ply + 1] + 1; }
                if (s >= beta) break;
            }
        }
    }
    tt.store(e, p.key, bm, toTt(best, ply), raw, 0, best >= beta ? B_LOWER : best > a0 && pvNode ? B_EXACT : B_UPPER, pvNode);
    return best;
}

int Searcher::search(const Position& p, int ply, int alpha, int beta, int depth, bool cut) {
    const bool pvNode = beta - alpha > 1, rootNode = ply == 0, inCheck = p.checkers != 0;
    if (depth <= 0) return qsearch(p, ply, alpha, beta);
    if (timeUp()) return 0;
    Stack* st = &stack[ply + 4]; const Move excluded = st->excluded;
    pvLen[ply] = 0; selDepth = std::max(selDepth, ply);
    if (!rootNode) {
        if (drawn(p)) return 0;
        if (ply >= MAX_PLY - 1) return inCheck ? 0 : evaluate(p, ply);
        alpha = std::max(alpha, ply - MATE); beta = std::min(beta, MATE - ply - 1);
        if (alpha >= beta) return alpha;
    }
    bool hit; TtEntry* e = tt.probe(p.key, hit); TtEntry tte = *e; if (excluded) hit = false;
    const int ts = hit ? fromTt(tte.score, ply) : 0; const u8 tb = hit ? tte.info & 3 : B_NONE;
    Move ttMove = hit ? tte.move : 0; const bool ttPv = pvNode || (hit && (tte.info & 4));
    if (!pvNode && !excluded && hit && tte.depth >= depth && (tb == B_EXACT || (tb == B_LOWER && ts >= beta) || (tb == B_UPPER && ts <= alpha))) return ts;
    if (!ttMove && !excluded && depth >= 4 && (pvNode || cut)) depth--;

    int raw = NO_EVAL, eval = NO_EVAL, stat = NO_EVAL;
    if (!inCheck) {
        if (excluded) stat = eval = st->eval;
        else {
            raw = hit && tte.eval != NO_EVAL ? tte.eval : evaluate(p, ply);
            stat = eval = std::clamp(raw * (200 - p.rule50) / 200 + correction(p), -MATE_IN + 1, MATE_IN - 1);
            if (hit && ((tb & B_LOWER && ts > eval) || (tb & B_UPPER && ts < eval)) && std::abs(ts) < MATE_IN) eval = ts;
        }
    }
    st->eval = stat;
    const bool improving = !inCheck && ((ply >= 2 && st[-2].eval != NO_EVAL) ? stat > st[-2].eval : (ply >= 4 && st[-4].eval != NO_EVAL) ? stat > st[-4].eval : true);
    st[1].killer = 0;
    Position q;

    if (!pvNode && !inCheck && !excluded && std::abs(beta) < MATE_IN) {
        if (depth <= 8 && eval - 75 * (depth - improving) >= beta && eval < MATE_IN) return beta + (eval - beta) / 3;
        if (depth <= 3 && eval + 280 * depth < alpha) { int s = qsearch(p, ply, alpha, alpha + 1); if (s <= alpha) return s; }
        if (depth >= 3 && eval >= beta && stat >= beta - 20 * depth + 100 && !nullOff && ply && st[-1].move && p.hasNonPawn(p.stm)) {
            int r = 4 + depth / 3 + std::min((eval - beta) / 200, 3);
            push(p, q, 0, ply); int s = -search(q, ply + 1, -beta, -beta + 1, depth - r, !cut); keys.pop_back();
            if (stop->load(std::memory_order_relaxed)) return 0;
            if (s >= beta) {
                if (s >= MATE_IN) s = beta;
                if (depth < 14) return s;
                nullOff = true; int v = search(p, ply, beta - 1, beta, depth - r, false); nullOff = false;
                if (v >= beta) return s;
            }
        }
        const int pb = beta + 200;
        if (depth >= 5 && !(hit && tte.depth >= depth - 3 && ts < pb)) {
            MoveList ml; p.gen(ml, true);
            for (int i = 0; i < ml.n; i++) {
                if (!p.see(ml.m[i], pb - stat)) continue;
                push(p, q, ml.m[i], ply);
                int s = -qsearch(q, ply + 1, -pb, -pb + 1);
                if (s >= pb) s = -search(q, ply + 1, -pb, -pb + 1, depth - 4, !cut);
                keys.pop_back(); if (stop->load(std::memory_order_relaxed)) return 0;
                if (s >= pb) { tt.store(e, p.key, ml.m[i], toTt(s, ply), raw, depth - 3, B_LOWER, false); return s; }
            }
        }
    }

    MoveList ml; p.gen(ml, false);
    if (!ml.n) return excluded ? alpha : inCheck ? ply - MATE : 0;
    i16 *c1 = st[-1].cont, *c2 = st[-2].cont, *c4 = st[-4].cont;
    int sc[256];
    auto quietHist = [&](Move m) { int k = p.board[from(m)] * 64 + to(m); return hist[p.stm][m & 4095] + c1[k] + c2[k] + c4[k] / 2; };
    auto victim = [&](Move m) { return flagOf(m) == EN_PASSANT ? 0 : isCapture(m) ? p.board[to(m)] % 6 : 6; };
    for (int i = 0; i < ml.n; i++) {
        Move m = ml.m[i];
        if (m == ttMove) sc[i] = 1 << 28;
        else if (isNoisy(m)) {
            int v = victim(m), h = capHist[p.board[from(m)]][to(m)][v];
            int val = (v % 6) * 16384 + h / 2 + (isPromo(m) && promoType(m) == QUEEN ? 80000 : 0);
            sc[i] = (isPromo(m) && promoType(m) != QUEEN) || !p.see(m, -h / 256) ? -(1 << 22) + val : (1 << 22) + val;
        } else sc[i] = m == st->killer ? 1 << 21 : quietHist(m);
    }

    Move bm = 0, quiets[64], noisies[64]; int nq = 0, nn = 0, best = -INF, moves = 0; const int a0 = alpha; bool skipQuiets = false;
    for (int i = 0; i < ml.n; i++) {
        int b = i; for (int j = i + 1; j < ml.n; j++) if (sc[j] > sc[b]) b = j;
        std::swap(sc[i], sc[b]); std::swap(ml.m[i], ml.m[b]); const Move m = ml.m[i];
        if (m == excluded) continue;
        const bool quiet = !isNoisy(m); if (quiet && skipQuiets) continue;
        moves++;
        const int h = quiet ? quietHist(m) : capHist[p.board[from(m)]][to(m)][victim(m)];
        int R = LMR[quiet][std::min(depth, 63)][std::min(moves, 63)];
        if (!rootNode && best > -MATE_IN && p.hasNonPawn(p.stm)) {
            const int ld = std::max(0, depth - 1 - R / 1024);
            if (quiet) {
                if (moves >= (4 + depth * depth) / (2 - improving)) { skipQuiets = true; continue; }
                if (!inCheck && ld <= 8 && stat + 110 + 95 * ld + h / 128 <= alpha) { skipQuiets = true; continue; }
                if (ld <= 4 && h < -4500 * depth) { skipQuiets = true; continue; }
                if (!p.see(m, -25 * ld * ld)) continue;
            } else if (depth <= 8 && !p.see(m, -95 * depth)) continue;
        }
        int ext = 0;
        if (!rootNode && depth >= 7 && m == ttMove && !excluded && tte.depth >= depth - 3 && (tb & B_LOWER) && std::abs(ts) < MATE_IN && ply < 2 * rootDepth) {
            const int sb = ts - 2 * depth;
            st->excluded = m; int s = search(p, ply, sb - 1, sb, (depth - 1) / 2, cut); st->excluded = 0; pvLen[ply] = 0;
            if (stop->load(std::memory_order_relaxed)) return 0;
            if (s < sb) ext = !pvNode && s < sb - 18 ? 2 : 1;
            else if (sb >= beta) return sb;
            else if (ts >= beta) ext = -2;
            else if (cut) ext = -1;
        }
        const u64 before = nodes.load(std::memory_order_relaxed);
        push(p, q, m, ply);
        const int nd = depth - 1 + ext; int s = -INF;
        if (depth >= 2 && moves > 1 + rootNode) {
            if (quiet) R -= h * 1024 / 12000; else R -= h * 1024 / 8000;
            R += 1024 * (!pvNode) / 2 + 1536 * cut + 700 * !improving - 1024 * ttPv - 1024 * (q.checkers != 0) - 900 * (m == st->killer);
            if (ttMove && isNoisy(ttMove) && quiet) R += 700;
            const int rd = std::clamp(nd - R / 1024, 1, std::max(1, nd));
            s = -search(q, ply + 1, -alpha - 1, -alpha, rd, true);
            if (s > alpha && rd < nd) {
                int d2 = nd + (s > best + 60 && best > -MATE_IN) - (s < best + 8);
                if (d2 > rd) s = -search(q, ply + 1, -alpha - 1, -alpha, d2, !cut);
            }
        } else if (!pvNode || moves > 1) s = -search(q, ply + 1, -alpha - 1, -alpha, nd, !cut);
        if (pvNode && (moves == 1 || s > alpha)) s = -search(q, ply + 1, -beta, -alpha, nd, false);
        keys.pop_back();
        if (stop->load(std::memory_order_relaxed)) return 0;
        if (rootNode) rootNodes[m & 4095] += nodes.load(std::memory_order_relaxed) - before;
        if (s > best) {
            best = s;
            if (s > alpha) {
                bm = m; alpha = s;
                if (pvNode) { pv[ply][0] = m; memcpy(pv[ply] + 1, pv[ply + 1], pvLen[ply + 1] * sizeof(Move)); pvLen[ply] = pvLen[ply + 1] + 1; }
                if (s >= beta) break;
            }
        }
        if (m != bm) { if (quiet) { if (nq < 64) quiets[nq++] = m; } else if (nn < 64) noisies[nn++] = m; }
    }
    if (!moves) return alpha;

    if (best >= beta) {
        const int bonus = std::min(170 * depth - 60, 1800), malus = -std::min(200 * depth, 1500);
        auto upd = [&](Move m, int v) {
            int k = p.board[from(m)] * 64 + to(m);
            bump(hist[p.stm][m & 4095], v); bump(c1[k], v); bump(c2[k], v); bump(c4[k], v / 2);
        };
        if (!isNoisy(bm)) { st->killer = bm; upd(bm, bonus); for (int i = 0; i < nq; i++) upd(quiets[i], malus); }
        else bump(capHist[p.board[from(bm)]][to(bm)][victim(bm)], bonus);
        for (int i = 0; i < nn; i++) bump(capHist[p.board[from(noisies[i])]][to(noisies[i])][victim(noisies[i])], malus);
    }
    const u8 bound = best >= beta ? B_LOWER : best > a0 ? B_EXACT : B_UPPER;
    if (!excluded) {
        if (!inCheck && !(bm && isNoisy(bm)) && std::abs(best) < MATE_IN && !(bound == B_LOWER && best <= stat) && !(bound == B_UPPER && best >= stat)) {
            int v = std::clamp((best - stat) * depth * 8, -4096, 4096);
            bump(corr[0][p.stm][p.pawnKey & 16383], v); bump(corr[1][p.stm][p.npKey[0] & 16383], v); bump(corr[2][p.stm][p.npKey[1] & 16383], v);
        }
        tt.store(e, p.key, bm, toTt(best, ply), raw, depth, bound, ttPv);
    }
    return best;
}

Result Searcher::think(const Position& p, const std::vector<u64>& history, const Limits& l, i64 overhead) {
    using namespace std::chrono;
    t0 = steady_clock::now(); root = p; keys = history; keys.reserve(history.size() + MAX_PLY + 8);
    if (keys.empty() || keys.back() != p.key) keys.push_back(p.key);
    nodes = 0; hardNodes = l.nodes; hardMs = softMs = 0; nullOff = false; memset(rootNodes, 0, sizeof rootNodes);
    if (stop == &own) own = false;
    if (l.moveTime) hardMs = std::max<i64>(1, l.moveTime - overhead);
    else if (l.time) {
        const i64 t = std::max<i64>(1, l.time - overhead);
        softMs = std::max<i64>(1, std::min<i64>(t / (l.movesToGo ? std::min(l.movesToGo, 30) + 2 : 24) + l.inc * 3 / 4, t / 2));
        hardMs = std::max<i64>(1, std::min<i64>(softMs * 4, t * (l.movesToGo == 1 ? 8 : 5) / 10));
    }
    for (auto& s : stack) s = Stack{0, 0, 0, NO_EVAL, &cont[12][0][0][0]};
    for (int c = 0; c < 2; c++) { acc[0].ok[c] = false; acc[0].mirror[c] = fileOf(p.kingSq(c)) > 3; }
    Result r; MoveList ml; p.gen(ml, false); if (!ml.n) return r;
    r.best = ml.m[0]; int stable = 0;
    for (int d = 1; d <= l.depth; d++) {
        rootDepth = d; selDepth = 0; int s, w = 14, a = -INF, b = INF, dd = d;
        if (d >= 5) a = std::max(r.score - w, -INF), b = std::min(r.score + w, INF);
        while (true) {
            s = search(root, 0, a, b, std::max(1, dd), false);
            if (stop->load(std::memory_order_relaxed)) break;
            if (s <= a) { b = (a + b) / 2; a = std::max(s - w, -INF); dd = d; }
            else if (s >= b) { b = std::min(s + w, INF); if (dd > d - 3) dd--; }
            else break;
            w += w / 2; if (w > 600) a = -INF, b = INF;
        }
        if (stop->load(std::memory_order_relaxed)) { if (pvLen[0] && d > 1 && pv[0][0]) r.best = pv[0][0]; break; }
        stable = pvLen[0] && pv[0][0] == r.best ? stable + 1 : 0;
        const int drop = r.score - s; if (pvLen[0]) r.best = pv[0][0]; r.score = s; r.depth = d;
        const i64 ms = duration_cast<milliseconds>(steady_clock::now() - t0).count(); u64 n = nodes;
        if (main && print) {
            for (auto* o : team) n += o->nodes;
            char sb[32]; if (std::abs(s) >= MATE_IN) snprintf(sb, 32, "mate %d", s > 0 ? (MATE - s + 1) / 2 : -(MATE + s) / 2); else snprintf(sb, 32, "cp %d", s);
            printf("info depth %d seldepth %d score %s nodes %llu nps %llu time %lld hashfull %d pv", d, selDepth, sb, n, n * 1000 / std::max<i64>(1, ms), ms, tt.full());
            for (int i = 0; i < pvLen[0]; i++) printf(" %s", toUci(pv[0][i]).c_str());
            printf("\n"); fflush(stdout);
        }
        if (!main) continue;
        if (l.softNodes && n >= l.softNodes) break;
        if (softMs) {
            const double frac = double(rootNodes[r.best & 4095]) / std::max<u64>(1, nodes);
            const double k = (2.15 - 1.5 * frac) * (1.2 - 0.05 * std::min(stable, 8)) * std::clamp(1.0 + drop * 0.01, 0.8, 1.5);
            if (ml.n == 1 || ms >= softMs * k) break;
        }
    }
    return r;
}
