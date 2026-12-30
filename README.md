# Yapper

A chess engine that teaches itself. It speaks UCI, so it loads into Arena and other chess apps.

It started as Mark, an engine with a hand written idea of a good position. Yapper keeps that as its first teacher, then learns a small neural network from its own games.

## Results

| opponent | time | wins | draws | losses |
|---|---|---|---|---|
| Rybka 2.3.2a | 12s + 0.2s | 31 | 5 | 4 |

Played with one thread each and the hand written eval, before any network was trained.

## Play and fight

Windows only. Build it first, and install Node.js for the battleground.

- `battleground.bat` opens the battleground at http://localhost:8123. Pick two engines and press fight. Games are saved to `arena/games.pgn`.
- Other engines are not included. The list expects the ones that come with Arena 3.5.1 in `C:\arena_3.5.1`, and hides any it can't find.
- Add more engines in `arena/engines.json`: a name, the path to the exe, and any UCI options.
- Finished games can be copied or downloaded as PGN.
- From a terminal: `node arena/match.mjs "Yapper" "Rybka 2.3.2a" 100 12 0.2 4` plays 100 games at 12 seconds plus 0.2 per move, 4 at a time. Much faster than that and Rybka stops thinking, so the score means nothing.

## Train

- `train.bat` keeps improving the network until you close it. Nothing finished is lost, it carries on next time.
- Each generation plays itself, trains a fresh network on the games, then plays the new one against the old one. The new one is only used if it scores better.
- Training data and every network live in `yapper-training` in your user folder. The one in use is `yapper.nnue`, next to the exe.

## Build

`build.bat` needs Visual Studio with the C++ workload. The cpu needs AVX2 and BMI2.

- `yapper perft` checks move generation against known counts.
- `yapper bench` prints a fixed node count, which only changes when the search does.
