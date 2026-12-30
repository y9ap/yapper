#include "board.h"

Tables T;

static u64 slide(int s, u64 occ, const int (*dirs)[2]) {
    u64 a = 0;
    for (int d = 0; d < 4; d++)
        for (int f = fileOf(s) + dirs[d][0], r = rankOf(s) + dirs[d][1]; f >= 0 && f < 8 && r >= 0 && r < 8; f += dirs[d][0], r += dirs[d][1]) {
            a |= bit(r * 8 + f);
            if (occ & bit(r * 8 + f)) break;
        }
    return a;
}

Tables::Tables() {
    static const int BD[4][2] = {{1,1},{1,-1},{-1,1},{-1,-1}}, RD[4][2] = {{1,0},{-1,0},{0,1},{0,-1}};
    static const int ND[8][2] = {{1,2},{2,1},{-1,2},{-2,1},{1,-2},{2,-1},{-1,-2},{-2,-1}};
    auto at = [](int f, int r) { return f >= 0 && f < 8 && r >= 0 && r < 8 ? bit(r * 8 + f) : 0ULL; };
    u64 *bp = bAtt, *rp = rAtt;
    for (int s = 0; s < 64; s++) {
        int f = fileOf(s), r = rankOf(s);
        pawn[WHITE][s] = at(f - 1, r + 1) | at(f + 1, r + 1);
        pawn[BLACK][s] = at(f - 1, r - 1) | at(f + 1, r - 1);
        knight[s] = king[s] = 0;
        for (auto& d : ND) knight[s] |= at(f + d[0], r + d[1]);
        for (int x = -1; x <= 1; x++) for (int y = -1; y <= 1; y++) if (x || y) king[s] |= at(f + x, r + y);
        u64 edges = ((0xFFULL | 0xFFULL << 56) & ~(0xFFULL << (8 * r))) | ((0x0101010101010101ULL | 0x8080808080808080ULL) & ~(0x0101010101010101ULL << f));
        bMask[s] = slide(s, 0, BD) & ~edges; rMask[s] = slide(s, 0, RD) & ~edges;
        bPtr[s] = bp; rPtr[s] = rp;
        for (u64 i = 0; i < 1ULL << popcnt(bMask[s]); i++) *bp++ = slide(s, _pdep_u64(i, bMask[s]), BD);
        for (u64 i = 0; i < 1ULL << popcnt(rMask[s]); i++) *rp++ = slide(s, _pdep_u64(i, rMask[s]), RD);
    }
    for (int a = 0; a < 64; a++) for (int b = 0; b < 64; b++) {
        between[a][b] = line[a][b] = 0;
        if (a == b) continue;
        for (auto dirs : {BD, RD}) if (slide(a, 0, dirs) & bit(b)) {
            line[a][b] = (slide(a, 0, dirs) & slide(b, 0, dirs)) | bit(a) | bit(b);
            between[a][b] = slide(a, bit(b), dirs) & slide(b, bit(a), dirs);
        }
    }
    Rng rng(20261229);
    for (auto& p : zPiece) for (auto& z : p) z = rng.next();
    for (auto& z : zCastle) z = rng.next();
    for (auto& z : zEp) z = rng.next();
    zSide = rng.next(); zCastle[0] = 0;
    memset(castleMask, 15, 64);
    castleMask[0] = 13; castleMask[4] = 12; castleMask[7] = 14;
    castleMask[56] = 7; castleMask[60] = 3; castleMask[63] = 11;
}

void Position::put(int pc, int s) {
    int c = pc / 6, pt = pc % 6;
    bb[pt] |= bit(s); col[c] |= bit(s); board[s] = u8(pc);
    u64 z = T.zPiece[pc][s]; key ^= z;
    if (pt == PAWN) pawnKey ^= z; else npKey[c] ^= z;
}
void Position::remove(int s) {
    int pc = board[s], c = pc / 6, pt = pc % 6;
    bb[pt] ^= bit(s); col[c] ^= bit(s); board[s] = NO_PIECE;
    u64 z = T.zPiece[pc][s]; key ^= z;
    if (pt == PAWN) pawnKey ^= z; else npKey[c] ^= z;
}

bool Position::setFen(const std::string& f) {
    memset(this, 0, sizeof *this); memset(board, NO_PIECE, 64); ep = NO_SQ;
    std::istringstream is(f); std::string b, s = "w", c = "-", e = "-"; int half = 0, full = 1;
    if (!(is >> b)) return false;
    is >> s >> c >> e >> half >> full;
    int sq = 56;
    for (char ch : b) {
        if (ch == '/') sq -= 16;
        else if (ch >= '1' && ch <= '8') sq += ch - '0';
        else { const char* p = strchr("PNBRQKpnbrqk", ch); if (!p || !*p || sq < 0 || sq > 63) return false; put(int(p - "PNBRQKpnbrqk"), sq++); }
    }
    if (popcnt(pieces(WHITE, KING)) != 1 || popcnt(pieces(BLACK, KING)) != 1) return false;
    stm = s == "b"; if (stm) key ^= T.zSide;
    auto has = [&](char ch) { return c.find(ch) != std::string::npos; };
    if (has('K') && board[4] == 5 && board[7] == 3) castling |= 1;
    if (has('Q') && board[4] == 5 && board[0] == 3) castling |= 2;
    if (has('k') && board[60] == 11 && board[63] == 9) castling |= 4;
    if (has('q') && board[60] == 11 && board[56] == 9) castling |= 8;
    key ^= T.zCastle[castling];
    if (e.size() == 2 && e[0] >= 'a' && e[0] <= 'h' && (e[1] == '3' || e[1] == '6')) {
        int es = (e[1] - '1') * 8 + e[0] - 'a';
        if (T.pawn[stm ^ 1][es] & pieces(stm, PAWN)) { ep = u8(es); key ^= T.zEp[fileOf(es)]; }
    }
    rule50 = u8(half < 0 ? 0 : half > 100 ? 100 : half); ply = u16((full > 0 ? full - 1 : 0) * 2 + stm);
    if (attackersTo(kingSq(stm ^ 1), occ()) & col[stm]) return false;
    checkers = attackersTo(kingSq(stm), occ()) & col[stm ^ 1];
    return true;
}

std::string Position::fen() const {
    std::string s;
    for (int r = 7; r >= 0; r--) {
        int e = 0;
        for (int f = 0; f < 8; f++) {
            int p = board[r * 8 + f];
            if (p == NO_PIECE) { e++; continue; }
            if (e) s += char('0' + e); e = 0; s += "PNBRQKpnbrqk"[p];
        }
        if (e) s += char('0' + e);
        if (r) s += '/';
    }
    s += stm ? " b " : " w ";
    if (!castling) s += '-';
    for (int i = 0; i < 4; i++) if (castling >> i & 1) s += "KQkq"[i];
    s += ' ';
    if (ep == NO_SQ) s += '-'; else { s += char('a' + fileOf(ep)); s += char('1' + rankOf(ep)); }
    return s + ' ' + std::to_string(rule50) + ' ' + std::to_string(ply / 2 + 1);
}

void Position::make(Move m, Dirty& d) {
    int f = from(m), t = to(m), fl = flagOf(m), us = stm, pc = board[f];
    d.nAdd = d.nSub = 0;
    auto sub = [&](int s) { d.subP[d.nSub] = board[s]; d.subS[d.nSub++] = u8(s); remove(s); };
    auto add = [&](int p, int s) { d.addP[d.nAdd] = u8(p); d.addS[d.nAdd++] = u8(s); put(p, s); };
    if (ep != NO_SQ) { key ^= T.zEp[fileOf(ep)]; ep = NO_SQ; }
    rule50 = pc % 6 == PAWN || (fl & 4) ? 0 : u8(rule50 + 1);
    if (fl == CASTLE_K || fl == CASTLE_Q) {
        int rf = fl == CASTLE_K ? f + 3 : f - 4, rt = fl == CASTLE_K ? f + 1 : f - 1;
        sub(f); sub(rf); add(pc, t); add(us * 6 + ROOK, rt);
    } else {
        sub(f);
        if (fl == EN_PASSANT) sub(t ^ 8); else if (fl & 4) sub(t);
        add(fl & 8 ? us * 6 + promoType(m) : pc, t);
        if (fl == DOUBLE_PUSH && (T.pawn[us][t ^ 8] & pieces(us ^ 1, PAWN))) { ep = u8(t ^ 8); key ^= T.zEp[fileOf(ep)]; }
    }
    key ^= T.zCastle[castling]; castling &= T.castleMask[f] & T.castleMask[t]; key ^= T.zCastle[castling];
    stm ^= 1; key ^= T.zSide; ply++;
    checkers = attackersTo(kingSq(stm), occ()) & col[us];
}

void Position::makeNull() {
    if (ep != NO_SQ) { key ^= T.zEp[fileOf(ep)]; ep = NO_SQ; }
    stm ^= 1; key ^= T.zSide; rule50++; ply++; checkers = 0;
}

void Position::gen(MoveList& ml, bool noisyOnly) const {
    const int us = stm, them = us ^ 1, k = kingSq(us);
    const u64 o = occ(), own = col[us], opp = col[them];
    u64 kt = T.king[k] & ~own; if (noisyOnly) kt &= opp;
    while (kt) { int t = popLsb(kt); if (!(attackersTo(t, o ^ bit(k)) & opp & ~bit(t))) ml.add(mk(k, t, opp & bit(t) ? CAPTURE : QUIET)); }
    if (checkers & (checkers - 1)) return;
    const u64 mask = checkers ? T.between[k][lsb(checkers)] | checkers : ~0ULL;

    u64 pinned = 0, snip = (bishopAtt(k, opp) & (bb[BISHOP] | bb[QUEEN]) & opp) | (rookAtt(k, opp) & (bb[ROOK] | bb[QUEEN]) & opp);
    while (snip) { u64 b = T.between[k][popLsb(snip)] & own; if (b && !(b & (b - 1))) pinned |= b; }

    const u64 target = mask & ~own & (noisyOnly ? opp : ~0ULL);
    for (int pt = KNIGHT; pt <= QUEEN; pt++) for (u64 b = pieces(us, pt); b;) {
        int s = popLsb(b);
        u64 a = pt == KNIGHT ? T.knight[s] : (pt != ROOK ? bishopAtt(s, o) : 0) | (pt != BISHOP ? rookAtt(s, o) : 0);
        a &= target; if (pinned & bit(s)) a &= T.line[k][s];
        while (a) { int t = popLsb(a); ml.add(mk(s, t, opp & bit(t) ? CAPTURE : QUIET)); }
    }
    const int up = us ? -8 : 8, lastR = us ? 0 : 7, startR = us ? 6 : 1;
    for (u64 b = pieces(us, PAWN); b;) {
        int s = popLsb(b); u64 lim = mask & (pinned & bit(s) ? T.line[k][s] : ~0ULL);
        for (u64 a = T.pawn[us][s] & opp & lim; a;) {
            int t = popLsb(a);
            if (rankOf(t) == lastR) for (int p = 3; p >= 0; p--) ml.add(mk(s, t, PROMO_CAPTURE + p)); else ml.add(mk(s, t, CAPTURE));
        }
        int t = s + up;
        if (!(o & bit(t))) {
            if (rankOf(t) == lastR) { if (lim & bit(t)) for (int p = 3; p >= 0; p--) ml.add(mk(s, t, PROMO + p)); }
            else if (!noisyOnly) {
                if (lim & bit(t)) ml.add(mk(s, t, QUIET));
                if (rankOf(s) == startR && !(o & bit(t + up)) && (lim & bit(t + up))) ml.add(mk(s, t + up, DOUBLE_PUSH));
            }
        }
        if (ep != NO_SQ && (T.pawn[us][s] & bit(ep))) {
            int cap = ep ^ 8; u64 after = (o ^ bit(s) ^ bit(cap)) | bit(ep);
            if (!(attackersTo(k, after) & opp & ~bit(cap))) ml.add(mk(s, ep, EN_PASSANT));
        }
    }
    if (!noisyOnly && !checkers) {
        auto safe = [&](int s) { return !(attackersTo(s, o) & opp); };
        if (castling & (us ? 4 : 1) && !(o & (bit(k + 1) | bit(k + 2))) && safe(k + 1) && safe(k + 2)) ml.add(mk(k, k + 2, CASTLE_K));
        if (castling & (us ? 8 : 2) && !(o & (bit(k - 1) | bit(k - 2) | bit(k - 3))) && safe(k - 1) && safe(k - 2)) ml.add(mk(k, k - 2, CASTLE_Q));
    }
}

bool Position::see(Move m, int threshold) const {
    static const int V[7] = {100, 320, 330, 500, 950, 0, 0};
    int f = from(m), t = to(m), fl = flagOf(m);
    if (fl == CASTLE_K || fl == CASTLE_Q) return threshold <= 0;
    int next = isPromo(m) ? promoType(m) : board[f] % 6;
    int bal = (fl == EN_PASSANT ? V[PAWN] : fl & 4 ? V[board[t] % 6] : 0) + (isPromo(m) ? V[next] - V[PAWN] : 0) - threshold;
    if (bal < 0) return false;
    bal -= V[next]; if (bal >= 0) return true;
    u64 o = (occ() ^ bit(f)) | bit(t); if (fl == EN_PASSANT) o ^= bit(t ^ 8);
    u64 diag = bb[BISHOP] | bb[QUEEN], orth = bb[ROOK] | bb[QUEEN], att = attackersTo(t, o) & o;
    int side = stm ^ 1;
    while (true) {
        u64 mine = att & col[side]; if (!mine) break;
        int pt = PAWN; while (!(mine & bb[pt])) pt++;
        side ^= 1;
        bal = -bal - 1 - V[pt];
        if (bal >= 0) { if (pt == KING && (att & col[side])) side ^= 1; break; }
        o ^= bit(lsb(mine & bb[pt]));
        if (pt == PAWN || pt == BISHOP || pt == QUEEN) att |= bishopAtt(t, o) & diag;
        if (pt == ROOK || pt == QUEEN) att |= rookAtt(t, o) & orth;
        att &= o;
    }
    return side != stm;
}

bool Position::insufficient() const {
    return !(bb[PAWN] | bb[ROOK] | bb[QUEEN]) && popcnt(occ()) <= 3;
}

std::string toUci(Move m) {
    if (!m) return "0000";
    std::string s{char('a' + fileOf(from(m))), char('1' + rankOf(from(m))), char('a' + fileOf(to(m))), char('1' + rankOf(to(m)))};
    if (isPromo(m)) s += "nbrq"[flagOf(m) & 3];
    return s;
}
Move Position::parse(const std::string& s) const {
    MoveList ml; gen(ml, false);
    for (int i = 0; i < ml.n; i++) if (toUci(ml.m[i]) == s) return ml.m[i];
    return 0;
}
u64 perft(const Position& p, int depth) {
    MoveList ml; p.gen(ml, false);
    if (depth <= 1) return depth ? ml.n : 1;
    u64 n = 0; Dirty d;
    for (int i = 0; i < ml.n; i++) { Position q = p; q.make(ml.m[i], d); n += perft(q, depth - 1); }
    return n;
}
