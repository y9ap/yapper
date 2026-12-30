#pragma once
#include "nnue.h"
#include <atomic>
#include <chrono>
#include <memory>
#include <vector>

constexpr int MATE = 32000, INF = 32001, MATE_IN = MATE - 256, MAX_PLY = 128, NO_EVAL = 32002;
enum : u8 { B_NONE, B_UPPER, B_LOWER, B_EXACT };

#pragma pack(push, 1)
struct TtEntry { u16 key; Move move; i16 score, eval; u8 depth, info; };
#pragma pack(pop)
struct alignas(32) TtCluster { TtEntry e[3]; u16 pad; };
static_assert(sizeof(TtCluster) == 32);

class Tt {
    std::unique_ptr<TtCluster[]> t; u64 n = 0;
public:
    u8 age = 0;
    void resize(size_t mb);
    void clear();
    void prefetch(u64 k) const { _mm_prefetch((const char*)&t[__umulh(k, n)], _MM_HINT_T0); }
    TtEntry* probe(u64 k, bool& hit);
    void store(TtEntry* e, u64 k, Move m, int score, int eval, int depth, u8 bound, bool pv);
    int full() const;
};

struct Limits {
    int depth = MAX_PLY - 1; u64 nodes = 0, softNodes = 0;
    i64 time = 0, inc = 0, moveTime = 0; int movesToGo = 0; bool infinite = false;
};
struct Result { Move best = 0; int score = 0, depth = 0; };

struct Stack { Move move, excluded, killer; int eval; i16* cont; };

class Searcher {
    Tt& tt; const Net* net;
    Position root; std::vector<u64> keys;
    Accum acc[MAX_PLY + 8];
    Stack stack[MAX_PLY + 8];
    Move pv[MAX_PLY + 2][MAX_PLY + 2]; int pvLen[MAX_PLY + 2];
    i16 hist[2][4096], capHist[12][64][7], corr[4][2][16384];
    i16 cont[13][64][12][64];
    u64 rootNodes[4096];
    std::chrono::steady_clock::time_point t0;
    i64 hardMs = 0, softMs = 0; u64 hardNodes = 0; int selDepth = 0, rootDepth = 0; bool nullOff = false;

    int evaluate(const Position& p, int ply);
    int correction(const Position& p) const;
    bool drawn(const Position& p) const;
    bool timeUp();
    int qsearch(const Position& p, int ply, int alpha, int beta);
    int search(const Position& p, int ply, int alpha, int beta, int depth, bool cut);
    void push(const Position& p, Position& q, Move m, int ply);
public:
    std::atomic<bool>* stop; std::atomic<bool> own{false};
    std::atomic<u64> nodes{0};
    bool main = true, print = false;
    std::vector<Searcher*> team;

    Searcher(Tt& t, const Net* n, std::atomic<bool>* s = nullptr) : tt(t), net(n) { stop = s ? s : &own; clear(); }
    void setNet(const Net* n) { net = n; }
    void clear();
    int staticEval(const Position& p);
    Result think(const Position& p, const std::vector<u64>& history, const Limits& l, i64 overhead = 20);
};
