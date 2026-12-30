import { spawn } from 'node:child_process';
import { createInterface } from 'node:readline';
import { readFileSync, appendFileSync, existsSync } from 'node:fs';
import { dirname, resolve, join } from 'node:path';
import { fileURLToPath } from 'node:url';

export const here = dirname(fileURLToPath(import.meta.url));
export const loadEngines = () => JSON.parse(readFileSync(join(here, 'engines.json'), 'utf8')).map(e => ({ ...e, path: resolve(here, e.path) })).filter(e => existsSync(e.path));

export class Engine {
  constructor(def) {
    this.def = def; this.dead = false; this.waiting = []; this.last = {};
    this.proc = spawn(def.path, def.args ?? [], { cwd: dirname(def.path), windowsHide: true });
    this.proc.on('error', () => this.fail()); this.proc.on('exit', () => this.fail()); this.proc.stdin.on('error', () => {});
    createInterface({ input: this.proc.stdout }).on('line', l => this.line(l.trim()));
  }
  fail() { this.dead = true; for (const w of this.waiting.splice(0)) { clearTimeout(w.timer); w.reject(new Error(`${this.def.name} stopped`)); } }
  line(l) {
    if (l.startsWith('info') && l.includes(' score ')) {
      const n = k => { const m = l.match(new RegExp(` ${k} (-?\\d+)`)); return m && +m[1]; };
      this.last = { depth: n('depth') ?? this.last.depth, cp: n('score cp'), mate: n('score mate'), nps: n('nps') ?? this.last.nps };
    }
    const i = this.waiting.findIndex(w => l === w.word || l.startsWith(w.word + ' '));
    if (i >= 0) { const [w] = this.waiting.splice(i, 1); clearTimeout(w.timer); w.resolve(l); }
  }
  send(s) { if (!this.dead) this.proc.stdin.write(s + '\n'); }
  ask(s, word, ms = 10000) {
    return new Promise((res, reject) => {
      if (this.dead) return reject(new Error(`${this.def.name} stopped`));
      const w = { word, resolve: res, reject };
      w.timer = setTimeout(() => { this.waiting = this.waiting.filter(x => x !== w); reject(new Error(`${this.def.name} did not answer`)); }, ms);
      this.waiting.push(w); this.send(s);
    });
  }
  async init() {
    await this.ask('uci', 'uciok');
    for (const [k, v] of Object.entries(this.def.options ?? {})) this.send(`setoption name ${k} value ${v}`);
    await this.ask('isready', 'readyok');
  }
  quit() { this.send('quit'); setTimeout(() => this.proc.kill(), 500).unref(); }
}

export async function referee() {
  const def = loadEngines().find(e => e.referee); if (!def) throw new Error('build yapper.exe first');
  const r = new Engine({ ...def, options: { Hash: 8 } }); await r.init();
  r.state = async moves => {
    r.send(`position startpos${moves.length ? ' moves ' + moves.join(' ') : ''}`);
    const [head, legal = ''] = (await r.ask('state', 'state')).split('|'); const [, status, check, ...fen] = head.trim().split(' ');
    return { status, check: check === '1', fen: fen.join(' '), legal: legal.trim().split(' ').filter(Boolean) };
  };
  r.opening = async seed => (await r.ask(`opening ${seed}`, 'opening', 30000)).split(' ').slice(1);
  return r;
}

const grid = fen => { const b = {}; fen.split(' ')[0].split('/').forEach((row, i) => { let f = 0; for (const c of row) if (c > '0' && c < '9') f += +c; else b['abcdefgh'[f++] + (8 - i)] = c; }); return b; };
export function san(before, move, after) {
  const b = grid(before.fen), a = move.slice(0, 2), z = move.slice(2, 4), p = b[a].toUpperCase(), end = after.status === 'checkmate' ? '#' : after.check ? '+' : '';
  if (p === 'K' && Math.abs(a.charCodeAt(0) - z.charCodeAt(0)) === 2) return (z[0] === 'g' ? 'O-O' : 'O-O-O') + end;
  const takes = b[z] || (p === 'P' && a[0] !== z[0]) ? 'x' : '';
  if (p === 'P') return (takes ? a[0] : '') + takes + z + (move[4] ? '=' + move[4].toUpperCase() : '') + end;
  const same = before.legal.filter(m => m.slice(2, 4) === z && m.slice(0, 2) !== a && b[m.slice(0, 2)] === b[a]).map(m => m.slice(0, 2));
  const mark = !same.length ? '' : same.every(s => s[0] !== a[0]) ? a[0] : same.every(s => s[1] !== a[1]) ? a[1] : a;
  return p + mark + takes + z + end;
}

export async function playGame({ white, black, ref, opening, base, inc, onMove = () => {}, stopped = () => false }) {
  const players = [white, black], moves = [...opening], names = []; const clock = [base, base];
  for (const p of players) { p.send('ucinewgame'); await p.ask('isready', 'readyok'); }
  let st = await ref.state([]);
  for (let i = 0; i < moves.length; i++) { const n = await ref.state(moves.slice(0, i + 1)); names.push(san(st, moves[i], n)); st = n; }
  onMove({ fen: st.fen, moves: names, clock, last: moves.at(-1) });
  let win = 0, lose = 0; const done = (result, reason) => ({ result, reason, sans: names, moves });
  while (!stopped()) {
    if (st.status === 'checkmate') return done(st.fen.split(' ')[1] === 'w' ? 0 : 1, 'checkmate');
    if (st.status !== 'playing') return done(.5, st.status);
    if (moves.length > 500) return done(.5, 'move limit');
    const s = moves.length & 1, p = players[s]; p.last = {}; let reply;
    p.send(`position startpos moves ${moves.join(' ')}`); const t = performance.now();
    try { reply = await p.ask(`go wtime ${Math.round(clock[0])} btime ${Math.round(clock[1])} winc ${inc} binc ${inc}`, 'bestmove', clock[s] + 5000); }
    catch (e) { return done(s, e.message); }
    clock[s] -= performance.now() - t; if (clock[s] < -30) return done(s, `${p.def.name} lost on time`); clock[s] = Math.max(1, clock[s]) + inc;
    const m = reply.split(' ')[1]; if (!st.legal.includes(m)) return done(s, `${p.def.name} played an illegal move, ${m}`);
    moves.push(m); const n = await ref.state(moves); names.push(san(st, m, n)); st = n;
    const { cp, mate } = p.last, v = (mate != null ? Math.sign(mate) * 9999 : cp ?? 0) * (s ? -1 : 1);
    win = v >= 900 ? win + 1 : 0; lose = v <= -900 ? lose + 1 : 0;
    onMove({ fen: st.fen, moves: names, clock, last: m, side: s, info: { ...p.last, white: v } });
    if (win >= 8) return done(1, 'both engines agree it is won'); if (lose >= 8) return done(0, 'both engines agree it is won');
  }
  return null;
}

export function elo(w, d, l) {
  const n = w + d + l; if (!n) return { elo: 0, error: null };
  const s = (w + d / 2) / n, f = x => { x = Math.min(.999, Math.max(.001, x)); return -400 * Math.log10(1 / x - 1); };
  const sd = Math.sqrt((w * (1 - s) ** 2 + d * (.5 - s) ** 2 + l * s ** 2) / n / n);
  return { elo: Math.round(f(s)), error: w === n || l === n ? null : Math.round((f(s + 1.96 * sd) - f(s - 1.96 * sd)) / 2) };
}

const pgn = (w, b, g, n, tc) => {
  const r = g.result === 1 ? '1-0' : g.result === 0 ? '0-1' : '1/2-1/2';
  return `[Event "yapper battleground"]\n[Site "local"]\n[Date "${new Date().toISOString().slice(0, 10).replaceAll('-', '.')}"]\n[Round "${n}"]\n[White "${w}"]\n[Black "${b}"]\n[Result "${r}"]\n[TimeControl "${tc}"]\n[Termination "${g.reason}"]\n\n${g.sans.map((m, i) => (i & 1 ? '' : `${i / 2 + 1}. `) + m).join(' ').replace(/(.{60,80}?) (?=\d+\. )/g, '$1\n')} ${r}\n\n`;
};

export async function runMatch({ a, b, games = 10, base = 10000, inc = 100, concurrency = 1, emit = () => {}, stopped = () => false, seed = Date.now() % 1e9 }) {
  const score = { w: 0, d: 0, l: 0 }; let next = 0, finished = 0; const openings = {};
  const worker = async board => {
    let ref, ea, eb; const fresh = async (e, def) => { if (e && !e.dead) return e; const x = new Engine(def); await x.init(); return x; };
    try {
      ref = await referee();
      while (!stopped()) {
        const g = next++; if (g >= games) break; ea = await fresh(ea, a); eb = await fresh(eb, b);
        const pair = g >> 1, opening = await (openings[pair] ??= ref.opening(seed + pair)); const flip = g & 1, W = flip ? eb : ea, B = flip ? ea : eb;
        emit('game', { board, n: g + 1, games, white: W.def.name, black: B.def.name });
        const r = await playGame({ white: W, black: B, ref, opening, base, inc, stopped, onMove: m => emit('move', { board, ...m }) });
        if (!r) break;
        const pts = flip ? 1 - r.result : r.result; score[pts === 1 ? 'w' : pts === 0 ? 'l' : 'd']++; finished++;
        const text = pgn(W.def.name, B.def.name, r, g + 1, `${base / 1000}+${inc / 1000}`); appendFileSync(join(here, 'games.pgn'), text);
        emit('result', { pgn: text, board, n: g + 1, result: r.result, reason: r.reason, white: W.def.name, black: B.def.name, score, ...elo(score.w, score.d, score.l), finished, games });
      }
    } finally { for (const e of [ref, ea, eb]) e?.quit(); }
  };
  await Promise.all(Array.from({ length: Math.min(concurrency, games) }, (_, i) => worker(i)));
  return { ...score, ...elo(score.w, score.d, score.l) };
}

if (process.argv[1] && resolve(process.argv[1]) === fileURLToPath(import.meta.url)) {
  const [an, bn, games = 20, base = 10, inc = 0.1, concurrency = 4] = process.argv.slice(2); const all = loadEngines(), find = n => all.find(e => e.name.toLowerCase() === n?.toLowerCase());
  const a = find(an), b = find(bn); if (!a || !b) { console.log('engines: ' + all.map(e => e.name).join(', ')); process.exit(1); }
  const reasons = {};
  const r = await runMatch({ a, b, games: +games, base: base * 1000, inc: inc * 1000, concurrency: +concurrency, emit: (k, d) => { if (k === 'result') { reasons[d.reason] = (reasons[d.reason] ?? 0) + 1; if (d.finished % 10 === 0) console.log(`${d.finished}/${d.games} +${d.score.w} =${d.score.d} -${d.score.l}`); } } });
  console.log(`${a.name} vs ${b.name}: +${r.w} =${r.d} -${r.l}, ${r.elo >= 0 ? '+' : ''}${r.elo} elo${r.error ? ` (+/- ${r.error})` : ''}`, JSON.stringify(reasons)); process.exit(0);
}
