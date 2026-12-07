<p align="center">
  <img src="docs/images/hero.png" alt="OpenMove on a reMarkable Paper Pro Move: home screen, the games tab and chess against Stockfish" width="100%">
</p>

# OpenMove

**No cloud, no subscriptions, no closed-source crap.** A launcher and 150+ offline apps for
the reMarkable Paper Pro Move. It runs on the stock OS and uninstalls cleanly.

The Paper Pro Move is great hardware that mostly gets used as a notebook. I wanted more out of
it, so I built this: a home screen with the weather, news and your day on it, plus a pile of
games, tools, reference books, a local AI model and a full chess engine. All of it runs on the
tablet itself. Nothing phones home and you don't need an account. Your notebooks are still
there, one tap away.

It's open source because a device you paid for should do what you want. Fork it, break it,
make it better.

[Install](docs/install.md) · [Configure](docs/configuration.md) · [News sources](docs/news.md) ·
[Offline AI](docs/ai.md) · [All apps](docs/apps.md) · [Build](docs/building.md) · [Write an app](docs/writing-apps.md)

---

## A local AI, on an e-ink tablet

<p align="center"><img src="docs/images/ai.png" alt="Chat, AI news summaries, Ask Wiki and Story Time running on the tablet" width="100%"></p>

Yes, really. OpenMove runs [llama.cpp](https://github.com/ggml-org/llama.cpp) with Qwen 2.5
**on the tablet's own two ARM cores**. No internet, no API key, no account.

- **Chat**: ask it anything with the on-screen keyboard. Conversations are saved.
- **News summaries**: one tap gives you a 2–3 sentence summary of any article, in the article's language.
- **Ask Wiki**: pulls a Wikipedia article and explains it like you're 10.
- **Story Time** and **Adventure**: bedtime stories and a text adventure written as you play.

Two sizes: **Fast** (0.5B, about 11 tokens/s) and **Smart** (1.5B, about 3 tokens/s). It's a tiny model,
so it's confidently wrong sometimes. Still kind of amazing that it runs at all.
Benchmarks and what didn't work are in [docs/ai.md](docs/ai.md).

Chess also has **Stockfish 17.1** built in. At full strength it searches 18 moves deep in 3 seconds.
It will destroy you, there are easier levels lol.

## Home screen

<p align="center"><img src="docs/images/home.png" alt="Two home screen layouts: headlines with Today, and the weekly forecast" width="100%"></p>

Big clock, weather with a daylight bar, battery and moon phase up top. Then your nine favourite apps,
and two panels you pick in **Settings**:

| Top panel | Bottom panel |
|---|---|
| Headlines from your news feeds | **Today**: next holiday, shopping list, habits, quote of the day |
| 7-day forecast | 112 Nearby (emergency alerts, Netherlands only) |
| Newly released AI models | |

On first start it asks for your city. That sets the weather, the time zone, the night sky and air quality.

## Games

<p align="center"><img src="docs/images/games.png" alt="Solitaire, Doom, Traffic Jam, Maze, Hitori, Roulette, Word Ladder and Adventure" width="100%"></p>

About 100 games and puzzles, all tuned for e-ink: no animations, big tap targets, and each one remembers where you left off.

- **Board**: chess (with Stockfish), draughts, checkers, backgammon, Go 9×9, mill, mancala, reversi, hex, walls, four in a row and more, each with its own AI opponent.
- **Cards**: 12 solitaires (Klondike, Spider, FreeCell, Yukon, Canfield, TriPeaks...), hearts, gin rummy, crazy eights.
- **Casino and dice**: blackjack, hold'em, video poker, roulette, craps, keno, liar's dice against bluffing bots, yacht, farkle. Chips are shared between them.
- **Puzzles**: sudoku, killer sudoku, kakuro, nonograms, hitori, star battle, futoshiki, light up, traffic jam (40 levels, all verified by a solver), water sort, a pen-drawn maze...
- **Words**: five-letter guessing, word hive, word ladder, cryptograms, jumble, hangman, trivia.
- **Doom**. On e-ink. With the [Freedoom](https://freedoom.github.io) data, or your own WAD.

## In case the internet ends

<p align="center"><img src="docs/images/know.png" alt="Survival guide, first aid, knots and a game rules sheet" width="100%"></p>

Every game has a **?** button with the full rules, so if WW3 ever comes you'll at least know how
to play all of them. There's also a shelf of offline reference:

- **Survival**: survival guide (water, fire, shelter, food, signalling), first aid, wild edibles with
  deadly look-alikes, field navigation, 12 knots with diagrams, Morse code (it can flash the front light).
- **Reference**: 195 countries, the solar system, a 314-event history timeline, 60 dinosaurs, 100 inventions,
  the periodic table, a math cheat sheet, a live sky map for your location.
- **Books**: download anything from Project Gutenberg once, then read it offline forever.

> The survival and first-aid guides are general reference, written with AI help and not checked
> by experts. Learn real first aid.

## Tools

<p align="center"><img src="docs/images/tools.png" alt="Sensors spirit level, weather, night sky and markets" width="100%"></p>

Notes with the pen, calculator, converter, timers, pomodoro, world clock, calendar with public
holidays, shopping list, habits, journal, flashcards, graphing, currency, markets...

The **Sensors** app uses hardware the stock software ignores: the accelerometer becomes a
spirit level and angle finder, there's an on-screen ruler (calibratable), a room thermometer,
battery health and pen battery.

Full list: [docs/apps.md](docs/apps.md).

## Install

You need developer mode (SSH). **On the Paper Pro family, turning on developer mode factory-resets
the tablet, so sync your notebooks first.** Full guide: [docs/install.md](docs/install.md).

```sh
scripts/sysroot.sh                 # grab the tablet's Qt libraries (build setup: docs/building.md)
rmshell/build.sh && rmnews/build.sh
scripts/deploy.sh                  # detect the tablet model and install OpenMove
scripts/news.sh world tech         # pick your news sources
scripts/build-llama.sh && scripts/fetch-models.sh   # optional: the offline AI (~1.4 GB)
scripts/build-stockfish.sh         # optional: Stockfish
rmdoom/build.sh && scripts/fetch-freedoom.sh   # optional: Doom
```

Select the full-size model explicitly with `scripts/deploy.sh --device paper-pro`.
Add `--default` to make OpenMove the startup screen.

Switching back and forth:

- **To OpenMove**: hold three fingers on the screen in the reMarkable interface.
- **To your notebooks**: System → *Open the reMarkable app*.

A reMarkable OS update removes OpenMove's services (your apps and data stay). Run `install.sh`
again afterwards, or turn off automatic updates.

Uninstall: `sh /home/root/rmshell/uninstall.sh` on the tablet. Your tablet is back to stock.

## News

Headlines on the home screen, a News app with a reader, and every hour a 4-page newspaper PDF
(*The Daily Move*) in your reMarkable library that you can scribble on. Choose sources from the
presets (world, UK, US, Canada, Australia, tech, science, sport, Dutch, German, French) or add
your own RSS feeds. See [docs/news.md](docs/news.md).

## How it works

A Qt Quick app (C++ and QML) that renders through reMarkable's own e-paper backend, so it looks
and refreshes like the stock UI. It runs as a systemd service that takes over the screen from
the reMarkable app and hands it back when you ask. Every app is a single QML file, so
[writing one](docs/writing-apps.md) is easy. [docs/building.md](docs/building.md) explains
the build.

## Status

This is a hobby project. It works on my tablet (Paper Pro Move, OS 3.29.1) and I use it every
day, but:

- Lots of the games were built quickly, and some will have bugs. Issues and PRs welcome.
- The full-size Paper Pro profile still needs testing on the tablet.
- You're messing with your tablet. It's all reversible, but it's on you.

## Credits

Built on Qt, llama.cpp, Qwen, Stockfish, doomgeneric, Freedoom, DejaVu and a lot of free
public APIs. See [docs/CREDITS.md](docs/CREDITS.md). OpenMove's own code is MIT.

Not affiliated with reMarkable. reMarkable and Paper Pro are their trademarks.
