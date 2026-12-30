#include "nnue.h"
#include <algorithm>
namespace {
enum { WP, WN, WB, WR, WQ, WK, BP, BN, BB, BR, BQ, BK };
struct Board { u64 pieces[12], occ[2], occBoth; int side; };
inline int popCount(u64 b) { return popcnt(b); }
inline int popLSB(u64& b) { return popLsb(b); }
inline u64 sqBB(int s) { return bit(s); }
inline u64 bishopAttacks(int s, u64 o) { return bishopAtt(s, o); }
inline u64 rookAttacks(int s, u64 o) { return rookAtt(s, o); }
inline u64 queenAttacks(int s, u64 o) { return bishopAtt(s, o) | rookAtt(s, o); }
inline int kingSquare(const Board& b, int c) { return lsb(b.pieces[c ? BK : WK]); }
const auto& knightAttacks = T.knight; const auto& kingAttacks = T.king; const auto& pawnAttacks = T.pawn;
const u64 FILE_A = 0x0101010101010101ULL;
const u64 fileMaskBB[8] = {FILE_A, FILE_A << 1, FILE_A << 2, FILE_A << 3, FILE_A << 4, FILE_A << 5, FILE_A << 6, FILE_A << 7};
static const int PST_PAWN_MG[64] = {
     0,  0,  0,  0,  0,  0,  0,  0,
     5, 10, 10,-20,-20, 10, 10,  5,
     5, -5,-10,  0,  0,-10, -5,  5,
     0,  0,  0, 20, 20,  0,  0,  0,
     5,  5, 10, 25, 25, 10,  5,  5,
    10, 10, 20, 30, 30, 20, 10, 10,
    50, 50, 50, 50, 50, 50, 50, 50,
     0,  0,  0,  0,  0,  0,  0,  0
};
static const int PST_KNIGHT_MG[64] = {
   -50,-40,-30,-30,-30,-30,-30,-50,
   -40,-20,  0,  5,  5,  0,-20,-40,
   -30,  5, 10, 15, 15, 10,  5,-30,
   -30,  0, 15, 20, 20, 15,  0,-30,
   -30,  5, 15, 20, 20, 15,  5,-30,
   -30,  0, 10, 15, 15, 10,  0,-30,
   -40,-20,  0,  0,  0,  0,-20,-40,
   -50,-40,-30,-30,-30,-30,-30,-50
};
static const int PST_BISHOP_MG[64] = {
   -20,-10,-10,-10,-10,-10,-10,-20,
   -10,  5,  0,  0,  0,  0,  5,-10,
   -10, 10, 10, 10, 10, 10, 10,-10,
   -10,  0, 10, 10, 10, 10,  0,-10,
   -10,  5,  5, 10, 10,  5,  5,-10,
   -10,  0,  5, 10, 10,  5,  0,-10,
   -10,  0,  0,  0,  0,  0,  0,-10,
   -20,-10,-10,-10,-10,-10,-10,-20
};
static const int PST_ROOK_MG[64] = {
     0,  0,  0,  5,  5,  0,  0,  0,
    -5,  0,  0,  0,  0,  0,  0, -5,
    -5,  0,  0,  0,  0,  0,  0, -5,
    -5,  0,  0,  0,  0,  0,  0, -5,
    -5,  0,  0,  0,  0,  0,  0, -5,
    -5,  0,  0,  0,  0,  0,  0, -5,
     5, 10, 10, 10, 10, 10, 10,  5,
     0,  0,  0,  0,  0,  0,  0,  0
};
static const int PST_QUEEN_MG[64] = {
   -20,-10,-10, -5, -5,-10,-10,-20,
   -10,  0,  5,  0,  0,  0,  0,-10,
   -10,  5,  5,  5,  5,  5,  0,-10,
     0,  0,  5,  5,  5,  5,  0, -5,
    -5,  0,  5,  5,  5,  5,  0, -5,
   -10,  0,  5,  5,  5,  5,  0,-10,
   -10,  0,  0,  0,  0,  0,  0,-10,
   -20,-10,-10, -5, -5,-10,-10,-20
};
static const int PST_KING_MG[64] = {
    20, 30, 10,  0,  0, 10, 30, 20,
    20, 20,  0,  0,  0,  0, 20, 20,
   -10,-20,-20,-20,-20,-20,-20,-10,
   -20,-30,-30,-40,-40,-30,-30,-20,
   -30,-40,-40,-50,-50,-40,-40,-30,
   -30,-40,-40,-50,-50,-40,-40,-30,
   -30,-40,-40,-50,-50,-40,-40,-30,
   -30,-40,-40,-50,-50,-40,-40,-30
};
static const int PST_PAWN_EG[64] = {
     0,  0,  0,  0,  0,  0,  0,  0,
    10, 10, 10, 10, 10, 10, 10, 10,
    20, 20, 20, 20, 20, 20, 20, 20,
    30, 30, 30, 30, 30, 30, 30, 30,
    50, 50, 50, 50, 50, 50, 50, 50,
    70, 70, 70, 70, 70, 70, 70, 70,
    90, 90, 90, 90, 90, 90, 90, 90,
     0,  0,  0,  0,  0,  0,  0,  0
};
static const int PST_KNIGHT_EG[64] = {
   -50,-40,-30,-30,-30,-30,-30,-50,
   -40,-20,  0,  5,  5,  0,-20,-40,
   -30,  5, 10, 15, 15, 10,  5,-30,
   -30,  0, 15, 20, 20, 15,  0,-30,
   -30,  5, 15, 20, 20, 15,  5,-30,
   -30,  0, 10, 15, 15, 10,  0,-30,
   -40,-20,  0,  0,  0,  0,-20,-40,
   -50,-40,-30,-30,-30,-30,-30,-50
};
static const int PST_BISHOP_EG[64] = {
   -20,-10,-10,-10,-10,-10,-10,-20,
   -10,  5,  0,  0,  0,  0,  5,-10,
   -10, 10, 10, 10, 10, 10, 10,-10,
   -10,  0, 10, 10, 10, 10,  0,-10,
   -10,  5,  5, 10, 10,  5,  5,-10,
   -10,  0,  5, 10, 10,  5,  0,-10,
   -10,  0,  0,  0,  0,  0,  0,-10,
   -20,-10,-10,-10,-10,-10,-10,-20
};
static const int PST_ROOK_EG[64] = {
     0,  0,  0,  5,  5,  0,  0,  0,
    -5,  0,  0,  0,  0,  0,  0, -5,
    -5,  0,  0,  0,  0,  0,  0, -5,
    -5,  0,  0,  0,  0,  0,  0, -5,
    -5,  0,  0,  0,  0,  0,  0, -5,
    -5,  0,  0,  0,  0,  0,  0, -5,
     5, 10, 10, 10, 10, 10, 10,  5,
     0,  0,  0,  0,  0,  0,  0,  0
};
static const int PST_QUEEN_EG[64] = {
   -20,-10,-10, -5, -5,-10,-10,-20,
   -10,  0,  5,  0,  0,  0,  0,-10,
   -10,  5,  5,  5,  5,  5,  0,-10,
     0,  0,  5,  5,  5,  5,  0, -5,
    -5,  0,  5,  5,  5,  5,  0, -5,
   -10,  0,  5,  5,  5,  5,  0,-10,
   -10,  0,  0,  0,  0,  0,  0,-10,
   -20,-10,-10, -5, -5,-10,-10,-20
};
static const int PST_KING_EG[64] = {
   -50,-30,-30,-30,-30,-30,-30,-50,
   -30,-30,  0,  0,  0,  0,-30,-30,
   -30,-10, 20, 30, 30, 20,-10,-30,
   -30,-10, 30, 40, 40, 30,-10,-30,
   -30,-10, 30, 40, 40, 30,-10,-30,
   -30,-10, 20, 30, 30, 20,-10,-30,
   -30,-20,-10,  0,  0,-10,-20,-30,
   -50,-40,-30,-20,-20,-30,-40,-50
};
static int kingAttackUnits(const Board &b, int byColor, uint64_t zone) {
    int units = 0;
    if (byColor == WHITE) {
        uint64_t t = b.pieces[WP]; while (t) { int s = popLSB(t); if (pawnAttacks[WHITE][s] & zone) units += 1; }
        t = b.pieces[WN]; while (t) { int s = popLSB(t); if (knightAttacks[s] & zone) units += 2; }
        t = b.pieces[WB]; while (t) { int s = popLSB(t); if (bishopAttacks(s, b.occBoth) & zone) units += 2; }
        t = b.pieces[WR]; while (t) { int s = popLSB(t); if (rookAttacks(s, b.occBoth) & zone) units += 3; }
        t = b.pieces[WQ]; while (t) { int s = popLSB(t); if (queenAttacks(s, b.occBoth) & zone) units += 5; }
    } else {
        uint64_t t = b.pieces[BP]; while (t) { int s = popLSB(t); if (pawnAttacks[BLACK][s] & zone) units += 1; }
        t = b.pieces[BN]; while (t) { int s = popLSB(t); if (knightAttacks[s] & zone) units += 2; }
        t = b.pieces[BB]; while (t) { int s = popLSB(t); if (bishopAttacks(s, b.occBoth) & zone) units += 2; }
        t = b.pieces[BR]; while (t) { int s = popLSB(t); if (rookAttacks(s, b.occBoth) & zone) units += 3; }
        t = b.pieces[BQ]; while (t) { int s = popLSB(t); if (queenAttacks(s, b.occBoth) & zone) units += 5; }
    }
    return units;
}

static int evaluate(const Board &b) {
    if ((b.pieces[WP]|b.pieces[BP])==0) {
        bool wMajor = (b.pieces[WQ]|b.pieces[WR])!=0;
        bool bMajor = (b.pieces[BQ]|b.pieces[BR])!=0;
        if (!wMajor && !bMajor) {
            int wMinor = popCount(b.pieces[WN]|b.pieces[WB]);
            int bMinor = popCount(b.pieces[BN]|b.pieces[BB]);
            if (wMinor<=1 && bMinor<=1) {
                if (wMinor+bMinor<=1) {
                    return (b.side==WHITE)? 0 : 0;
                }
            }
        }
    }

    int mg = 0, eg = 0;
    int phase = 0;

    auto addPiece = [&](int sq, int mgV, int egV, int mgP, int egP, int ph) {
        mg += mgV + mgP; eg += egV + egP; phase += ph;
    };
    auto subPiece = [&](int sq, int mgV, int egV, int mgP, int egP, int ph) {
        mg -= mgV + mgP; eg -= egV + egP; phase += ph;
    };

    uint64_t bb;
    bb=b.pieces[WP]; while(bb){int s=popLSB(bb); addPiece(s,100,100,PST_PAWN_MG[s],PST_PAWN_EG[s],0);}
    bb=b.pieces[WN]; while(bb){int s=popLSB(bb); addPiece(s,320,320,PST_KNIGHT_MG[s],PST_KNIGHT_EG[s],1);}
    bb=b.pieces[WB]; while(bb){int s=popLSB(bb); addPiece(s,330,330,PST_BISHOP_MG[s],PST_BISHOP_EG[s],1);}
    bb=b.pieces[WR]; while(bb){int s=popLSB(bb); addPiece(s,500,500,PST_ROOK_MG[s],PST_ROOK_EG[s],2);}
    bb=b.pieces[WQ]; while(bb){int s=popLSB(bb); addPiece(s,900,900,PST_QUEEN_MG[s],PST_QUEEN_EG[s],4);}
    bb=b.pieces[WK]; while(bb){int s=popLSB(bb); addPiece(s,0,0,PST_KING_MG[s],PST_KING_EG[s],0);}

    bb=b.pieces[BP]; while(bb){int s=popLSB(bb); int m=s^56; subPiece(s,100,100,PST_PAWN_MG[m],PST_PAWN_EG[m],0);}
    bb=b.pieces[BN]; while(bb){int s=popLSB(bb); int m=s^56; subPiece(s,320,320,PST_KNIGHT_MG[m],PST_KNIGHT_EG[m],1);}
    bb=b.pieces[BB]; while(bb){int s=popLSB(bb); int m=s^56; subPiece(s,330,330,PST_BISHOP_MG[m],PST_BISHOP_EG[m],1);}
    bb=b.pieces[BR]; while(bb){int s=popLSB(bb); int m=s^56; subPiece(s,500,500,PST_ROOK_MG[m],PST_ROOK_EG[m],2);}
    bb=b.pieces[BQ]; while(bb){int s=popLSB(bb); int m=s^56; subPiece(s,900,900,PST_QUEEN_MG[m],PST_QUEEN_EG[m],4);}
    bb=b.pieces[BK]; while(bb){int s=popLSB(bb); int m=s^56; subPiece(s,0,0,PST_KING_MG[m],PST_KING_EG[m],0);}

    if (popCount(b.pieces[WB]) >= 2) { mg += 30; eg += 30; }
    if (popCount(b.pieces[BB]) >= 2) { mg -= 30; eg -= 30; }

    const int passedBonusMG[8] = {0, 5, 12, 22, 38, 62, 95, 0};
    const int passedBonusEG[8] = {0, 12, 25, 45, 75, 120, 180, 0};
    uint64_t wpawns = b.pieces[WP];
    uint64_t bpawns = b.pieces[BP];
    for (int f = 0; f < 8; ++f) {
        int w = popCount(wpawns & fileMaskBB[f]);
        int bl = popCount(bpawns & fileMaskBB[f]);
        if (w > 1) { mg -= 12 * (w - 1); eg -= 15 * (w - 1); }
        if (bl > 1) { mg += 12 * (bl - 1); eg += 15 * (bl - 1); }
        if (w == 1) {
            bool neigh = false;
            if (f > 0 && (wpawns & fileMaskBB[f-1])) neigh = true;
            if (f < 7 && (wpawns & fileMaskBB[f+1])) neigh = true;
            if (!neigh) { mg -= 10; eg -= 12; }
        }
        if (bl == 1) {
            bool neigh = false;
            if (f > 0 && (bpawns & fileMaskBB[f-1])) neigh = true;
            if (f < 7 && (bpawns & fileMaskBB[f+1])) neigh = true;
            if (!neigh) { mg += 10; eg += 12; }
        }
    }
    {
        uint64_t tmp = wpawns;
        while (tmp) {
            int s = popLSB(tmp);
            int f = fileOf(s), r = rankOf(s);
            bool passed = true;
            for (int df = -1; df <= 1; ++df) {
                int nf = f + df;
                if (nf < 0 || nf > 7) continue;
                uint64_t ahead = 0;
                for (int rr = r + 1; rr < 8; ++rr) ahead |= sqBB(rr * 8 + nf);
                if (bpawns & ahead) { passed = false; break; }
            }
            if (passed) { mg += passedBonusMG[r]; eg += passedBonusEG[r]; }
        }
        tmp = bpawns;
        while (tmp) {
            int s = popLSB(tmp);
            int f = fileOf(s), r = rankOf(s);
            bool passed = true;
            for (int df = -1; df <= 1; ++df) {
                int nf = f + df;
                if (nf < 0 || nf > 7) continue;
                uint64_t ahead = 0;
                for (int rr = r - 1; rr >= 0; --rr) ahead |= sqBB(rr * 8 + nf);
                if (wpawns & ahead) { passed = false; break; }
            }
            if (passed) { int mr = 7 - r; mg -= passedBonusMG[mr]; eg -= passedBonusEG[mr]; }
        }
    }
    {
        uint64_t tmp = b.pieces[WR];
        while (tmp) {
            int s = popLSB(tmp);
            int f = fileOf(s), r = rankOf(s);
            bool ownPawn = (wpawns & fileMaskBB[f]) != 0;
            bool enemyPawn = (bpawns & fileMaskBB[f]) != 0;
            if (!ownPawn && !enemyPawn) { mg += 18; eg += 18; }
            else if (!ownPawn) { mg += 10; eg += 10; }
            if (r == 6) { mg += 18; eg += 25; }
            for (int rr = r + 1; rr < 8; ++rr) {
                int ps = rr * 8 + f;
                if (wpawns & sqBB(ps)) {
                    bool passed = true;
                    for (int df = -1; df <= 1; ++df) {
                        int nf = f + df;
                        if (nf < 0 || nf > 7) continue;
                        uint64_t ahead = 0;
                        for (int aar = rr + 1; aar < 8; ++aar) ahead |= sqBB(aar * 8 + nf);
                        if (bpawns & ahead) { passed = false; break; }
                    }
                    if (passed) { mg += 22; eg += 28; }
                    break;
                }
            }
        }
        tmp = b.pieces[BR];
        while (tmp) {
            int s = popLSB(tmp);
            int f = fileOf(s), r = rankOf(s);
            bool ownPawn = (bpawns & fileMaskBB[f]) != 0;
            bool enemyPawn = (wpawns & fileMaskBB[f]) != 0;
            if (!ownPawn && !enemyPawn) { mg -= 18; eg -= 18; }
            else if (!ownPawn) { mg -= 10; eg -= 10; }
            if (r == 1) { mg -= 18; eg -= 25; }
            for (int rr = r - 1; rr >= 0; --rr) {
                int ps = rr * 8 + f;
                if (bpawns & sqBB(ps)) {
                    bool passed = true;
                    for (int df = -1; df <= 1; ++df) {
                        int nf = f + df;
                        if (nf < 0 || nf > 7) continue;
                        uint64_t ahead = 0;
                        for (int aar = rr - 1; aar >= 0; --aar) ahead |= sqBB(aar * 8 + nf);
                        if (wpawns & ahead) { passed = false; break; }
                    }
                    if (passed) { mg -= 22; eg -= 28; }
                    break;
                }
            }
        }
    }
    {
        int wks = kingSquare(b, WHITE);
        if (wks >= 0) {
            int kf = fileOf(wks), kr = rankOf(wks);
            if (kr < 3) {
                for (int df = -1; df <= 1; ++df) {
                    int nf = kf + df, nr = kr + 1;
                    if (nf < 0 || nf > 7 || nr > 7) continue;
                    if (!(wpawns & sqBB(nr * 8 + nf))) { mg -= 22; eg -= 5; }
                }
                if (!(wpawns & fileMaskBB[kf])) { mg -= 12; }
            }
        }
        int bks = kingSquare(b, BLACK);
        if (bks >= 0) {
            int kf = fileOf(bks), kr = rankOf(bks);
            if (kr > 4) {
                for (int df = -1; df <= 1; ++df) {
                    int nf = kf + df, nr = kr - 1;
                    if (nf < 0 || nf > 7 || nr < 0) continue;
                    if (!(bpawns & sqBB(nr * 8 + nf))) { mg += 22; eg += 5; }
                }
                if (!(bpawns & fileMaskBB[kf])) { mg += 12; }
            }
        }
    }
    {
        uint64_t ownW = b.occ[WHITE], ownB = b.occ[BLACK];
        uint64_t t = b.pieces[WN];
        while (t) { int s = popLSB(t); mg += 3 * popCount(knightAttacks[s] & ~ownW); eg += 3 * popCount(knightAttacks[s] & ~ownW); }
        t = b.pieces[BN];
        while (t) { int s = popLSB(t); mg -= 3 * popCount(knightAttacks[s] & ~ownB); eg -= 3 * popCount(knightAttacks[s] & ~ownB); }
        t = b.pieces[WB];
        while (t) { int s = popLSB(t); int c = popCount(bishopAttacks(s, b.occBoth) & ~ownW); mg += 2 * c; eg += 2 * c; }
        t = b.pieces[BB];
        while (t) { int s = popLSB(t); int c = popCount(bishopAttacks(s, b.occBoth) & ~ownB); mg -= 2 * c; eg -= 2 * c; }
        t = b.pieces[WR];
        while (t) { int s = popLSB(t); int c = popCount(rookAttacks(s, b.occBoth) & ~ownW); mg += 1 * c; eg += 1 * c; }
        t = b.pieces[BR];
        while (t) { int s = popLSB(t); int c = popCount(rookAttacks(s, b.occBoth) & ~ownB); mg -= 1 * c; eg -= 1 * c; }
        t = b.pieces[WQ];
        while (t) { int s = popLSB(t); int c = popCount(queenAttacks(s, b.occBoth) & ~ownW); mg += 1 * c; eg += 1 * c; }
        t = b.pieces[BQ];
        while (t) { int s = popLSB(t); int c = popCount(queenAttacks(s, b.occBoth) & ~ownB); mg -= 1 * c; eg -= 1 * c; }
    }
    {
        int wks = kingSquare(b, WHITE);
        int bks = kingSquare(b, BLACK);
        if (wks >= 0 && bks >= 0) {
            int wu = kingAttackUnits(b, BLACK, kingAttacks[wks]);
            int bu = kingAttackUnits(b, WHITE, kingAttacks[bks]);
            int wpen = std::min(350, wu * wu * 3);
            int bpen = std::min(350, bu * bu * 3);
            mg += (bpen - wpen);
            eg += (bpen - wpen) / 4;
        }
    }

    if (phase > 24) phase = 24;
    int score = (mg * phase + eg * (24 - phase)) / 24;
    score += (b.side==WHITE)? 10 : -10;
    return (b.side==WHITE)? score : -score;
}
}
int markEval(const Position& p) {
    Board b;
    for (int c = 0; c < 2; c++) { b.occ[c] = p.col[c]; for (int t = 0; t < 6; t++) b.pieces[c * 6 + t] = p.pieces(c, t); }
    b.occBoth = p.occ(); b.side = p.stm;
    return evaluate(b);
}
