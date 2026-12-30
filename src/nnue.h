#pragma once
#include "board.h"

constexpr int HL = 256, BUCKETS = 8, QA = 255, QB = 64, SCALE = 400;

struct alignas(64) Net {
    i16 ft[768][HL]; i16 ftBias[HL]; i16 out[BUCKETS][2 * HL]; i32 outBias[BUCKETS];
    bool load(const std::string& path);
    bool save(const std::string& path) const;
};

inline int feature(int persp, int pc, int sq, bool mirror) {
    int s = persp ? sq ^ 56 : sq; if (mirror) s ^= 7;
    return (((pc / 6) ^ persp) * 6 + pc % 6) * 64 + s;
}
inline int bucketOf(int pieces) { return (pieces - 2) / 4; }

struct alignas(64) Accum { i16 v[2][HL]; Dirty d; bool ok[2], mirror[2]; };

int markEval(const Position& p);
int netEval(const Net& n, Accum* top, const Accum* base, const Position& p);
