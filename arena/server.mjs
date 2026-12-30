import { createServer } from 'node:http';
import { readFileSync, existsSync } from 'node:fs';
import { join } from 'node:path';
import { homedir } from 'node:os';
import { here, loadEngines, runMatch } from './match.mjs';

const PORT = +(process.env.PORT ?? 8123), HISTORY = join(homedir(), 'yapper-training', 'run', 'history.jsonl');
const FILES = { '/': ['index.html', 'text/html; charset=utf-8'], '/app.js': ['app.js', 'text/javascript; charset=utf-8'], '/style.css': ['style.css', 'text/css; charset=utf-8'], '/onest.woff2': ['onest.woff2', 'font/woff2'], '/games.pgn': ['games.pgn', 'text/plain; charset=utf-8'] };
const viewers = new Set(); let match = null, boards = {}, status = null;
const send = (type, data) => { const s = `event: ${type}\ndata: ${JSON.stringify(data)}\n\n`; for (const v of viewers) v.write(s); };
const training = () => existsSync(HISTORY) ? readFileSync(HISTORY, 'utf8').trim().split('\n').filter(Boolean).map(l => JSON.parse(l)) : [];
const games = () => { const f = join(here, 'games.pgn'); return existsSync(f) ? readFileSync(f, 'utf8').split(/(?=^\[Event )/m).filter(g => g.trim()) : []; };
const tag = (g, k) => g.match(new RegExp(`^\\[${k} "([^"]*)"`, 'm'))?.[1] ?? '';
const json = (res, code, body) => { res.writeHead(code, { 'content-type': 'application/json' }); res.end(JSON.stringify(body)); };

async function start({ a, b, games, seconds, inc, boards: n }) {
  const all = loadEngines(), A = all.find(e => e.name === a), B = all.find(e => e.name === b); if (!A || !B) throw new Error('pick two engines');
  const lim = (x, lo, hi, d) => Math.min(hi, Math.max(lo, Number.isFinite(+x) ? +x : d));
  const me = match = { stop: false }; boards = {}; status = { a, b, games: lim(games, 1, 1000, 10), running: true, score: { w: 0, d: 0, l: 0 }, elo: 0, error: null, finished: 0 }; send('status', status);
  try {
    await runMatch({ a: A, b: { ...B, name: A === B ? `${B.name} 2` : B.name }, games: status.games, base: lim(seconds, 1, 3600, 10) * 1000, inc: lim(inc, 0, 60, .1) * 1000, concurrency: lim(n, 1, 6, 1), stopped: () => me.stop, emit: (type, d) => {
      if (type === 'result') { Object.assign(status, { score: d.score, elo: d.elo, error: d.error, finished: d.finished }); boards[d.board].over = d; } else boards[d.board] = { ...(type === 'game' ? {} : boards[d.board]), ...d };
      send(type, d); if (type === 'result') send('status', status);
    } });
  } catch (e) { status.problem = e.message; } finally { if (match === me) match = null; status.running = false; send('status', status); }
}

createServer(async (req, res) => {
  const host = req.headers.host; if (host !== `localhost:${PORT}` && host !== `127.0.0.1:${PORT}`) return json(res, 403, { error: 'local only' });
  const url = req.url.split('?')[0];
  if (req.method === 'POST') {
    if (req.headers.origin !== `http://${host}`) return json(res, 403, { error: 'local only' });
    let body = ''; for await (const c of req) if ((body += c).length > 4096) return json(res, 413, { error: 'too big' });
    if (url === '/stop') { if (match) match.stop = true; return json(res, 200, {}); }
    if (url === '/start') { if (match) return json(res, 409, { error: 'a match is already running' }); try { const o = JSON.parse(body); start(o).catch(e => { match = null; send('status', { running: false, problem: e.message }); }); return json(res, 200, {}); } catch { return json(res, 400, { error: 'bad request' }); } }
    return json(res, 404, {});
  }
  if (url === '/engines') return json(res, 200, loadEngines().map(({ name, rating }) => ({ name, rating })));
  if (url === '/games') return json(res, 200, games().map((pgn, i) => ({ id: i + 1, white: tag(pgn, 'White'), black: tag(pgn, 'Black'), result: tag(pgn, 'Result'), reason: tag(pgn, 'Termination'), pgn })).slice(-30).reverse());
  if (url === '/training') return json(res, 200, training());
  if (url === '/live') { res.writeHead(200, { 'content-type': 'text/event-stream', 'cache-control': 'no-store' }); viewers.add(res); req.on('close', () => viewers.delete(res)); res.write(`event: all\ndata: ${JSON.stringify({ status, boards })}\n\n`); return; }
  const f = FILES[url]; if (!f || !existsSync(join(here, f[0]))) return json(res, 404, {});
  res.writeHead(200, { 'content-type': f[1], 'cache-control': 'no-cache' }); res.end(readFileSync(join(here, f[0])));
}).on('error', e => { console.log(e.code === 'EADDRINUSE' ? 'the battleground is already open in another window. close that one first if you want to restart it.' : e.message); process.exitCode = 1; }).listen(PORT, '127.0.0.1', () => console.log(`battleground open at http://localhost:${PORT}`));
