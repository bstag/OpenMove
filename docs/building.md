# Building from source

Everything is built for **aarch64 Linux** and runs on the stock OS. The launcher links
against the tablet's own Qt 6.10, which is **not** in this repo. You copy it from your tablet.

## Build environment

Any aarch64 Linux with a compiler works. I use a [Lima](https://lima-vm.io) VM on an Apple
Silicon Mac:

```sh
limactl create --name rmbuild --vm-type vz template://ubuntu-24.04
limactl start rmbuild
limactl shell rmbuild sudo apt-get install -y g++ make cmake git patchelf qt6-base-dev qt6-declarative-dev
```

The scripts default to that VM. On a native aarch64 machine (a Raspberry Pi 5, an Ampere
server, Asahi Linux...) set `BUILD_VM=none`.

Lima mounts your home directory at the same path, so keep the repo under `~`.

## Steps

```sh
scripts/sysroot.sh          # copy the Qt libraries from your tablet into ./sysroot (gitignored)
rmshell/build.sh            # the launcher -> rmshell/rmshell
rmnews/build.sh             # news fetcher -> rmnews/rmnews (see rmnews/README.md)
rmdoom/build.sh             # Doom -> rmdoom/rmdoom (static)
scripts/deploy.sh           # copy to the tablet
```

Both Paper Pro models use the same build scripts. Copy the Qt libraries from the tablet
you are building for. Select its profile at deploy time with `scripts/deploy.sh --device paper-pro`
or `scripts/deploy.sh --device paper-pro-move`, or let the script detect the model.

The headers come from Ubuntu's Qt 6.4 while the libraries are the tablet's 6.10. That works
because the launcher only uses stable API and links with `--allow-shlib-undefined`, and the
binary's interpreter and rpath are patched to the tablet's.

## Iterating on apps

QML doesn't need a rebuild:

```sh
scripts/deploy.sh qml       # copy the qml folder and restart the launcher
```

To open a page straight away, set `RMSHELL_PAGE` in `/home/root/rmshell/env`, e.g.
`RMSHELL_PAGE=app:ChessGame`, and restart the launcher.

A quick load check without touching the screen (catches QML errors, not behaviour: timers
don't run in this mode because the real launcher owns the display):

```sh
RMSHELL_PAGE=app:ChessGame QT_QPA_PLATFORM=offscreen timeout 6 /home/root/rmshell/rmshell 2>&1 | grep -E '\.qml|\.js'
```

Set `RMSHELL_DEVICE=paper-pro` for a direct launch using the full-size profile. The service
reads this setting from `/home/root/rmshell/device.env`, which deployment writes.

Screenshot of what the screen shows: `kill -USR1 $(systemctl show -p MainPID --value rmshell)`,
then read `/tmp/rmshell.png`.

## Layout

```
rmshell/            launcher: C++ (Qt Quick on the epaper backend) + QML apps
  main.cpp sys.h      system bits: battery, light, files, config.json, sensors
  live.cpp            weather, AI-model feed, P2000 collector
  llm.cpp engine.cpp  local LLM server and Stockfish (UCI) bridges
  ink.cpp pen.cpp     pen input and the notes canvas
  doom.cpp            runs rmdoom and blits its frames
  qml/                every page and app, one file each (+ .js for logic)
  qml/rules/          the "?" rules sheet for each game
  units/              systemd services
rmnews/             RSS -> headlines.json + "The Daily Move" PDF
rmdoom/             doomgeneric with a framebuffer backend
scripts/            deploy, news, build and download helpers
docs/               you are here
```
