const $ = s => document.querySelector(s), el = (t, c, x) => { const e = document.createElement(t); if (c) e.className = c; if (x != null) e.textContent = x; return e; };
const SHAPES = {
  p: '<circle cx="50" cy="32" r="14"/><path d="M37 47h26l-6 6c1 13 6 20 13 26H30c7-6 12-13 13-26z"/><rect x="25" y="77" width="50" height="11" rx="5"/>',
  n: '<path d="M31 78c0-17 17-23 17-35-8 7-15 9-21 7-6-3-5-10 0-15l14-14 1-11 9 8c21 3 28 23 25 60z"/><rect x="24" y="77" width="54" height="11" rx="5"/><circle class="e" cx="45" cy="30" r="3"/>',
  b: '<circle cx="50" cy="15" r="6"/><path d="M50 20c15 11 21 22 16 34-2 5-6 7-6 11l4 13H36l4-13c0-4-4-6-6-11-5-12 1-23 16-34z"/><path class="l" d="M50 34v16M42 42h16"/><rect x="25" y="77" width="50" height="11" rx="5"/>',
  r: '<path d="M27 16h11v9h7v-9h10v9h7v-9h11v20l-8 7 3 35H32l3-35-8-7z"/><rect x="22" y="77" width="56" height="11" rx="5"/>',
  q: '<circle cx="17" cy="27" r="6"/><circle cx="38" cy="18" r="6"/><circle cx="62" cy="18" r="6"/><circle cx="83" cy="27" r="6"/><path d="M18 31l14 21 6-30 12 27 12-27 6 30 14-21-10 47H28z"/><rect x="24" y="77" width="52" height="11" rx="5"/>',
  k: '<path d="M46 6h8v8h8v8h-8v9h-8v-9h-8v-8h8z"/><path d="M50 40c6-12 32-12 32 7 0 13-10 19-12 31H30c-2-12-12-18-12-31 0-19 26-19 32-7z"/><rect x="24" y="77" width="52" height="11" rx="5"/>' };
const piece = c => { const w = c < 'a', d = el('div', 'pc'); d.dataset.c = c; d.innerHTML = `<svg viewBox="0 0 100 100" fill="${w ? '#fffaf5' : '#2a100d'}" stroke="${w ? '#2a100d' : '#f3dccd'}" stroke-width="3" stroke-linejoin="round">${SHAPES[c.toLowerCase()]}</svg>`; return d; };
const at = s => [s.charCodeAt(0) - 97, 8 - s[1]];
const views = {};

function view(id) {
  if (views[id]) return views[id];
  $('#boards .empty')?.remove();
  const root = el('article', 'pillow game'), top = el('div', 'side'), low = el('div', 'side'), wrap = el('div', 'wrap'), bar = el('div', 'bar'), fill = el('i'), board = el('div', 'board'), moves = el('p', 'moves'), note = el('p', 'note');
  bar.append(fill); wrap.append(bar, board); root.append(top, wrap, low, moves, note); $('#boards').append(root);
  return views[id] = { root, top, low, fill, board, moves, note, pieces: {} };
}
function draw(v, fen, last) {
  const want = {}; fen.split(' ')[0].split('/').forEach((r, y) => { let x = 0; for (const c of r) if (c > '0' && c < '9') x += +c; else want[`${x++},${y}`] = c; });
  if (last) { const a = at(last).join(), z = at(last.slice(2)).join(); if (v.pieces[a] && !want[a]) { v.pieces[z]?.remove(); v.pieces[z] = v.pieces[a]; delete v.pieces[a]; } }
  for (const k in v.pieces) if (want[k] !== v.pieces[k].dataset.c) { v.pieces[k].remove(); delete v.pieces[k]; }
  v.board.querySelectorAll('.sq').forEach(s => s.remove());
  if (last) for (const s of [last, last.slice(2)]) { const [x, y] = at(s), q = el('div', 'sq'); q.style.left = x * 12.5 + '%'; q.style.top = y * 12.5 + '%'; v.board.prepend(q); }
  for (const k in want) { if (!v.pieces[k]) v.board.append(v.pieces[k] = piece(want[k])); const [x, y] = k.split(','); v.pieces[k].style.transform = `translate(${x * 100}%,${y * 100}%)`; }
}
const clock = ms => { const s = Math.max(0, ms) / 1000; return s < 60 ? s.toFixed(1) : `${Math.floor(s / 60)}:${String(Math.floor(s % 60)).padStart(2, '0')}`; };
function game(d) { const v = view(d.board); Object.values(v.pieces).forEach(p => p.remove()); v.pieces = {}; v.info = {}; v.fill.style.height = '50%'; v.names = [d.white, d.black]; v.note.textContent = `game ${d.n} of ${d.games}`; }
function move(d) {
  const v = view(d.board); draw(v, d.fen, d.last); if (d.info) v.info[d.side] = d.info;
  [v.low, v.top].forEach((e, s) => { const i = v.info?.[s]; e.replaceChildren(el('b', '', v.names?.[s] ?? ''), el('span', '', `${i ? `${i.mate != null ? 'mate ' + i.mate : ((i.cp ?? 0) / 100).toFixed(2)}, depth ${i.depth ?? 0}, ` : ''}${clock(d.clock[s])}`)); });
  if (d.info) v.fill.style.height = 100 / (1 + 10 ** (-d.info.white / 400)) + '%';
  v.moves.textContent = d.moves.map((m, i) => (i & 1 ? '' : i / 2 + 1 + '. ') + m).join(' '); v.moves.scrollTop = 1e6;
}
async function copy(b, text) {
  try { await navigator.clipboard.writeText(text); } catch { const t = el('textarea'); t.value = text; document.body.append(t); t.select(); document.execCommand('copy'); t.remove(); }
  b.textContent = 'copied'; setTimeout(() => b.textContent = 'copy pgn', 1500);
}
function exports(g) {
  const box = el('span', 'export'), c = el('button', '', 'copy pgn'), d = el('button', '', 'download'); c.type = d.type = 'button';
  c.onclick = () => copy(c, g.pgn);
  d.onclick = () => { const a = el('a'); a.href = URL.createObjectURL(new Blob([g.pgn], { type: 'application/x-chess-pgn' })); a.download = `${g.white} vs ${g.black} ${g.id ?? g.n}.pgn`.replace(/[^\w .-]/g, ''); a.click(); setTimeout(() => URL.revokeObjectURL(a.href), 5000); };
  box.append(c, d); return box;
}
async function past() {
  const list = await (await fetch('/games')).json(); $('#past').hidden = !list.length;
  $('#past ol').replaceChildren(...list.map(g => { const li = el('li'); li.append(el('span', '', `${g.white} vs ${g.black}, ${g.result.replace('1/2-1/2', 'draw')}, ${g.reason}`), exports(g)); return li; }));
}
const over = d => { const w = d.result === 1 ? d.white : d.result === 0 ? d.black : null; view(d.board).note.textContent = `${w ? w + ' wins' : 'draw'}, ${d.reason}`; if (d.pgn) lastGame(d); };
function lastGame(d) { const v = view(d.board); v.last?.remove(); v.last = el('div', 'last'); v.last.append(el('span', '', `game ${d.n}`), exports(d)); v.root.append(v.last); }
function status(s) {
  if (!s) return; $('#go').textContent = s.running ? 'stop' : 'fight'; $('#go').dataset.on = s.running ? 1 : ''; if (!s.score) return; $('#score').hidden = false;
  $('#na').textContent = s.a; $('#nb').textContent = s.b; $('#sa').textContent = s.score.w + s.score.d / 2; $('#sb').textContent = s.score.l + s.score.d / 2;
  $('#sum').textContent = s.problem ?? `${s.finished} of ${s.games} played, ${s.score.d} drawn${s.finished ? `, ${s.elo >= 0 ? '+' : ''}${s.elo} elo${s.error ? ' ± ' + s.error : ''}` : ''}`;
}
async function training() {
  const t = await (await fetch('/training')).json(); $('#training').hidden = !t.length;
  $('#training ol').replaceChildren(...t.slice(-8).reverse().map(g => { const li = el('li'); li.append(el('b', '', `generation ${g.gen}`), el('span', '', `${(g.positions / 1e6).toFixed(1)}m positions, ${g.elo >= 0 ? '+' : ''}${Math.round(g.elo)} elo, ${g.promoted ? 'promoted' : 'not kept'}`)); return li; }));
}
$('#setup').addEventListener('submit', async e => {
  e.preventDefault(); if ($('#go').dataset.on) return void fetch('/stop', { method: 'POST' });
  for (const k in views) { views[k].root.remove(); delete views[k]; }
  const r = await fetch('/start', { method: 'POST', body: JSON.stringify(Object.fromEntries(new FormData(e.target))) }); if (!r.ok) $('#go').textContent = (await r.json()).error;
});
(async () => {
  const list = await (await fetch('/engines')).json(); document.querySelectorAll('select').forEach((s, i) => { s.append(...list.map(e => new Option(e.rating ? `${e.name} (${e.rating})` : e.name, e.name))); s.selectedIndex = Math.min(i * 2, list.length - 1); });
  const live = new EventSource('/live'); const on = (t, f) => live.addEventListener(t, e => f(JSON.parse(e.data)));
  on('all', d => { status(d.status); for (const k in d.boards) { const b = { ...d.boards[k], board: k }; game(b); if (b.fen) move(b); if (b.over) over(b.over); } }); on('status', status); on('game', game); on('move', move); on('result', d => { over(d); past(); });
  past(); training(); setInterval(training, 30000);
})();
