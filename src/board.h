#pragma once
#include <immintrin.h>
#include <intrin.h>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <sstream>
#include <string>

using u8 = uint8_t; using u16 = uint16_t; using u32 = uint32_t; using u64 = uint64_t;
using i8 = int8_t; using i16 = int16_t; using i32 = int32_t; using i64 = int64_t;

enum : int { WHITE, BLACK };
enum : int { PAWN, KNIGHT, BISHOP, ROOK, QUEEN, KING };
constexpr int NO_PIECE = 12, NO_SQ = 64;

inline int popcnt(u64 b) { return (int)_mm_popcnt_u64(b); }
inline int lsb(u64 b) { return (int)_tzcnt_u64(b); }
inline int popLsb(u64& b) { int s = lsb(b); b &= b - 1; return s; }
constexpr u64 bit(int s) { return 1ULL << s; }
constexpr int fileOf(int s) { return s & 7; }
constexpr int rankOf(int s) { return s >> 3; }

using Move = u16;
enum : int { QUIET, DOUBLE_PUSH, CASTLE_K, CASTLE_Q, CAPTURE, EN_PASSANT, PROMO = 8, PROMO_CAPTURE = 12 };
constexpr Move mk(int f, int t, int flag) { return Move(f | t << 6 | flag << 12); }
constexpr int from(Move m) { return m & 63; }
constexpr int to(Move m) { return m >> 6 & 63; }
constexpr int flagOf(Move m) { return m >> 12; }
constexpr bool isCapture(Move m) { return flagOf(m) & 4; }
constexpr bool isPromo(Move m) { return flagOf(m) & 8; }
constexpr bool isNoisy(Move m) { return flagOf(m) & 12; }
constexpr int promoType(Move m) { return KNIGHT + (flagOf(m) & 3); }

struct MoveList {
    Move m[256]; int n = 0;
    void add(Move x) { m[n++] = x; }
};

struct Tables {
    u64 pawn[2][64], knight[64], king[64], between[64][64], line[64][64];
    u64 bMask[64], rMask[64]; u64 *bPtr[64], *rPtr[64];
    u64 bAtt[5248], rAtt[102400];
    u64 zPiece[12][64], zCastle[16], zEp[8], zSide;
    u8 castleMask[64];
    Tables();
};
extern Tables T;

inline u64 bishopAtt(int s, u64 occ) { return T.bPtr[s][_pext_u64(occ, T.bMask[s])]; }
inline u64 rookAtt(int s, u64 occ) { return T.rPtr[s][_pext_u64(occ, T.rMask[s])]; }

struct Dirty { u8 nAdd = 0, nSub = 0; u8 addP[2], addS[2], subP[2], subS[2]; };

struct Position {
    u64 bb[6], col[2], key, pawnKey, npKey[2], checkers;
    u8 board[64]; u8 stm, castling, ep, rule50; u16 ply;

    u64 occ() const { return col[0] | col[1]; }
    u64 pieces(int c, int pt) const { return col[c] & bb[pt]; }
    int kingSq(int c) const { return lsb(pieces(c, KING)); }
    bool hasNonPawn(int c) const { return col[c] & ~(bb[PAWN] | bb[KING]); }

    u64 attackersTo(int s, u64 o) const {
        return (T.pawn[BLACK][s] & pieces(WHITE, PAWN)) | (T.pawn[WHITE][s] & pieces(BLACK, PAWN)) |
               (T.knight[s] & bb[KNIGHT]) | (T.king[s] & bb[KING]) |
               (bishopAtt(s, o) & (bb[BISHOP] | bb[QUEEN])) | (rookAtt(s, o) & (bb[ROOK] | bb[QUEEN]));
    }
    void put(int pc, int s);
    void remove(int s);
    bool setFen(const std::string& fen);
    std::string fen() const;
    void make(Move m, Dirty& d);
    void makeNull();
    void gen(MoveList& ml, bool noisyOnly) const;
    bool see(Move m, int threshold) const;
    bool insufficient() const;
    Move parse(const std::string& s) const;
};
std::string toUci(Move m);
u64 perft(const Position& p, int depth);
inline const char* START_FEN = "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1";

struct Rng {
    u64 s;
    static u64 mix(u64 z) { z = (z ^ z >> 30) * 0xBF58476D1CE4E5B9ULL; z = (z ^ z >> 27) * 0x94D049BB133111EBULL; return z ^ z >> 31; }
    explicit Rng(u64 seed) : s(mix(mix(seed + 0x9E3779B97F4A7C15ULL) ^ 0x1234567)) {}
    u64 next() { return mix(s += 0x9E3779B97F4A7C15ULL); }
    u64 below(u64 n) { return next() % n; }
};
