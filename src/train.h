#pragma once
#include "search.h"
#include <string>
#include <vector>

struct Packed { u64 occ; u8 pieces[16]; i16 score; u8 result, pad[5]; };
static_assert(sizeof(Packed) == 32);

struct GenOptions { std::string out; u64 positions = 1000000, nodes = 5000, seed = 0; int threads = 8; };
struct MatchScore { int wins = 0, draws = 0, losses = 0; double elo() const; double error() const; };
struct TrainOptions {
    std::vector<std::string> data; std::string out, checkpoint; bool resume = false;
    double passes = 8, lr = 0.001, lrEnd = 0.00002, wdl = 0.25; int batch = 16384, threads = 8;
};
struct LoopOptions { std::string dir, live; double hours = 1; u64 positions = 4000000, window = 60000000, nodes = 5000; int threads = 8, games = 400; };

bool randomOpening(Rng& rng, Searcher& s, Position& p, std::vector<u64>& keys, std::string* moves, int limit);
u64 generate(const Net* net, const GenOptions& o);
MatchScore match(const Net* a, const Net* b, int games, u64 nodes, int threads, u64 seed);
bool train(const TrainOptions& o);
void trainLoop(const LoopOptions& o);
