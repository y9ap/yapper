#define NOMINMAX
#include <windows.h>
#include "train.h"
#include <algorithm>
#include <cstdio>
#include <iostream>
#include <map>
#include <thread>

static std::string exeDir() { char b[MAX_PATH]; GetModuleFileNameA(nullptr, b, MAX_PATH); std::string s = b; return s.substr(0, s.find_last_of("\\/") + 1); }

struct Uci {
    Tt tt; std::unique_ptr<Net> net = std::make_unique<Net>(); bool haveNet = false; int threads = 1; i64 overhead = 20;
    std::vector<std::unique_ptr<Searcher>> team; std::atomic<bool> stop{false}; std::thread worker; Position p; std::vector<u64> keys;

    Uci() { tt.resize(64); p.setFen(START_FEN); keys = {p.key}; loadNet(exeDir() + "yapper.nnue"); build(); }
    void loadNet(const std::string& path) { auto n = std::make_unique<Net>(); if (n->load(path)) { net = std::move(n); haveNet = true; } else printf("info string could not load %s, using the hand written eval\n", path.c_str()); fflush(stdout); }
    void build() { team.clear(); for (int i = 0; i < threads; i++) { team.push_back(std::make_unique<Searcher>(tt, haveNet ? net.get() : nullptr, &stop)); team[i]->main = !i; } team[0]->print = true; for (int i = 1; i < threads; i++) team[0]->team.push_back(team[i].get()); }
    void halt() { stop = true; if (worker.joinable()) worker.join(); }
    void position(std::istringstream& is) {
        std::string w, f; is >> w; Position q; std::vector<u64> k;
        if (w == "startpos") { f = START_FEN; is >> w; } else while (is >> w && w != "moves") f += w + " ";
        if (!q.setFen(f)) { printf("info string bad fen\n"); fflush(stdout); return; }
        k = {q.key}; Dirty d; while (is >> w) { if (w == "moves") continue; Move m = q.parse(w); if (!m) break; q.make(m, d); k.push_back(q.key); }
        p = q; keys = std::move(k);
    }
    void go(std::istringstream& is) {
        halt(); stop = false; Limits l; std::string w; i64 x;
        while (is >> w) {
            if (w == "infinite" || w == "ponder") { l.infinite = true; continue; }
            if (!(is >> x)) break;
            if (w == (p.stm ? "btime" : "wtime")) l.time = std::max<i64>(1, x); else if (w == (p.stm ? "binc" : "winc")) l.inc = x;
            else if (w == "movestogo") l.movesToGo = (int)x; else if (w == "movetime") l.moveTime = std::max<i64>(1, x); else if (w == "depth") l.depth = (int)std::clamp<i64>(x, 1, MAX_PLY - 1); else if (w == "nodes") l.nodes = x;
        }
        tt.age = (tt.age + 1) & 31;
        worker = std::thread([this, l] {
            std::vector<std::thread> help; for (size_t i = 1; i < team.size(); i++) help.emplace_back([this, i] { Limits f; team[i]->think(p, keys, f, 0); });
            Result r = team[0]->think(p, keys, l, overhead);
            while (l.infinite && !stop) Sleep(1);
            stop = true; for (auto& h : help) h.join();
            printf("bestmove %s\n", toUci(r.best).c_str()); fflush(stdout);
        });
    }
    void option(std::istringstream& is) {
        std::string w, name, value; is >> w; while (is >> w && w != "value") name += (name.empty() ? "" : " ") + w; std::getline(is >> std::ws, value); halt();
        if (name == "Hash") tt.resize(std::clamp(atoi(value.c_str()), 1, 65536)); else if (name == "Threads") threads = std::clamp(atoi(value.c_str()), 1, 256), build();
        else if (name == "Move Overhead") overhead = std::clamp(atoi(value.c_str()), 0, 5000); else if (name == "EvalFile" && value != "default") loadNet(value), build();
    }
    void state() {
        MoveList ml; p.gen(ml, false); int rep = 0; for (int i = (int)keys.size() - 3; i >= 0 && i >= (int)keys.size() - 1 - p.rule50; i -= 2) rep += keys[i] == p.key;
        const char* s = !ml.n ? (p.checkers ? "checkmate" : "stalemate") : p.rule50 >= 100 ? "fifty" : rep >= 2 ? "repetition" : p.insufficient() ? "material" : "playing";
        printf("state %s %d %s |", s, p.checkers != 0, p.fen().c_str()); for (int i = 0; i < ml.n; i++) printf(" %s", toUci(ml.m[i]).c_str()); printf("\n"); fflush(stdout);
    }
    void opening(u64 seed) { Rng r(seed); Position q; std::vector<u64> k; std::string s; stop = false; team[0]->print = false; while (!randomOpening(r, *team[0], q, k, &s, 60)) stop = false; team[0]->print = true; printf("opening %s\n", s.c_str()); fflush(stdout); }
    void loop() {
        std::string line, w;
        while (std::getline(std::cin, line)) {
            std::istringstream is(line); w.clear(); is >> w;
            if (w == "uci") { printf("id name Yapper 1.0\nid author yap\noption name Hash type spin default 64 min 1 max 65536\noption name Threads type spin default 1 min 1 max 256\noption name Move Overhead type spin default 20 min 0 max 5000\noption name EvalFile type string default default\nuciok\n"); fflush(stdout); }
            else if (w == "isready") { printf("readyok\n"); fflush(stdout); }
            else if (w == "ucinewgame") { halt(); tt.clear(); for (auto& s : team) s->clear(); }
            else if (w == "position") { halt(); position(is); } else if (w == "go") go(is); else if (w == "stop") halt(); else if (w == "setoption") option(is);
            else if (w == "state") state(); else if (w == "opening") { halt(); u64 s = 0; is >> s; opening(s); }
            else if (w == "eval") { printf("eval %d\n", team[0]->staticEval(p)); fflush(stdout); }
            else if (w == "quit") break;
        }
        halt();
    }
};

static void bench() {
    static const char* F[] = {START_FEN, "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1", "8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1", "r4rk1/1pp1qppp/p1np1n2/2b1p1B1/2B1P1b1/P1NP1N2/1PP1QPPP/R4RK1 w - - 0 10", "r1bq1rk1/pp3ppp/2n1pn2/2pp4/3P4/2PBPN2/PP1N1PPP/R2QK2R w KQ - 0 8", "8/8/1p1k4/p1p2p2/P1P2P2/1P1K4/8/8 w - - 0 1"};
    Uci u; u.team[0]->print = false; u64 n = 0; auto t = std::chrono::steady_clock::now();
    for (auto f : F) { Position p; p.setFen(f); Limits l; l.depth = 16; u.stop = false; u.tt.clear(); u.team[0]->clear(); u.team[0]->think(p, {}, l); n += u.team[0]->nodes; }
    double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - t).count(); printf("%llu nodes %.0f nps\n", n, n / s);
}

static int perftSuite() {
    struct { const char* f; int d; u64 n; } S[] = {{START_FEN, 6, 119060324}, {"r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1", 5, 193690690}, {"8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1", 6, 11030083},
        {"r3k2r/Pppp1ppp/1b3nbN/nP6/BBP1P3/q4N2/Pp1P2PP/R2Q1RK1 w kq - 0 1", 5, 15833292}, {"rnbq1k1r/pp1Pbppp/2p5/8/2B5/8/PPP1NnPP/RNBQK2R w KQ - 1 8", 5, 89941194}, {"r4rk1/1pp1qppp/p1np1n2/2b1p1B1/2B1P1b1/P1NP1N2/1PP1QPPP/R4RK1 w - - 0 10", 5, 164075551}};
    int bad = 0; for (auto& s : S) { Position p; p.setFen(s.f); u64 n = perft(p, s.d); bad += n != s.n; printf("%s depth %d: %llu, expected %llu\n", n == s.n ? "ok " : "BAD", s.d, n, s.n); } return bad;
}

int main(int argc, char** argv) {
    if (argc < 2) { Uci().loop(); return 0; }
    std::string cmd = argv[1]; std::map<std::string, std::string> a; for (int i = 2; i + 1 < argc; i += 2) a[argv[i][0] == '-' ? argv[i] + 1 : argv[i]] = argv[i + 1];
    auto s = [&](const char* k, std::string d) { return a.count(k) ? a[k] : d; }; auto num = [&](const char* k, double d) { return a.count(k) ? atof(a[k].c_str()) : d; };
    const int threads = (int)num("threads", std::max(1u, std::thread::hardware_concurrency() * 3 / 4)); auto net = std::make_unique<Net>(), other = std::make_unique<Net>();
    if (cmd == "bench") { bench(); return 0; }
    if (cmd == "perft") return perftSuite();
    SetPriorityClass(GetCurrentProcess(), BELOW_NORMAL_PRIORITY_CLASS); SetThreadExecutionState(ES_CONTINUOUS | ES_SYSTEM_REQUIRED);
    if (cmd == "learn") { LoopOptions o; o.dir = s("dir", exeDir() + "training"); o.live = s("net", exeDir() + "yapper.nnue"); o.hours = num("hours", 1); o.positions = (u64)num("positions", 4e6); o.nodes = (u64)num("nodes", 5000); o.window = (u64)num("window", 6e7); o.games = (int)num("games", 400); o.threads = threads; trainLoop(o); return 0; }
    if (cmd == "datagen") { bool h = net->load(s("net", "")); generate(h ? net.get() : nullptr, {s("out", "data.bin"), (u64)num("positions", 1e6), (u64)num("nodes", 5000), GetTickCount64(), threads}); return 0; }
    if (cmd == "train") { TrainOptions o; std::istringstream is(s("data", "")); std::string f; while (std::getline(is, f, ',')) o.data.push_back(f); o.out = s("out", "new.nnue"); o.checkpoint = s("weights", "weights.bin"); o.resume = num("resume", 0) != 0; o.passes = num("passes", 8); o.lr = num("lr", .001); o.wdl = num("wdl", .25); o.threads = threads; return !train(o); }
    if (cmd == "match") { bool x = net->load(s("a", "")), y = other->load(s("b", "")); MatchScore m = match(x ? net.get() : nullptr, y ? other.get() : nullptr, (int)num("games", 200), (u64)num("nodes", 5000), threads, (u64)num("seed", 1)); printf("%d wins %d draws %d losses, %+.0f elo (+/- %.0f)\n", m.wins, m.draws, m.losses, m.elo(), m.error()); return 0; }
    printf("commands: learn, datagen, train, match, bench, perft. no command starts uci\n"); return 1;
}
