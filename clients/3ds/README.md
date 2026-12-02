# Pocket Mortys RE - Nintendo 3DS client

Foundation build of the 3DS port. Today it is the online client: it signs in to the same server as the
Windows port (create an account or log in with the console keyboard), shows your profile, arena energy and
online Mortys, and the arena leaderboard. Accounts are shared, so a Windows account works on the 3DS.

## Get a build

Every push that touches `clients/3ds` builds `pocket-mortys-re.3dsx` on GitHub Actions
(workflow **3ds-client** - download the artifact from the run). Copy it to `sdmc:/3ds/` and start it from
the Homebrew Launcher. The login token is kept in `sdmc:/3ds/pocket-mortys-re/online_token.txt`.

Controls: A continue / log in, X create account / refresh, Y leaderboard, SELECT log out, START exit.

## Build locally

1. Install devkitPro (https://devkitpro.org/wiki/Getting_Started) with `3ds-dev`, then
   `dkp-pacman -S 3ds-curl 3ds-mbedtls 3ds-zlib`.
2. Download https://curl.se/ca/cacert.pem to `romfs/cacert.pem` (HTTPS needs it - the 3DS's own TLS
   is too old for the server).
3. `make` → `pocket-mortys-re.3dsx`. `make test` runs the host tests with gcc (no devkitPro needed).

## Layout

| File | What it is |
|---|---|
| `source/main.c` | screens, input, citro2d drawing (system font, no game assets), network worker thread |
| `source/api.c/.h` | online API: health, login/register, state, energy, leaderboard |
| `source/json.c/.h` | small allocation-free JSON reader + string escaping |
| `source/net_curl.c` | HTTPS transport (libcurl + mbedTLS); `net.h` is the interface |
| `tests/host_test.c` | JSON + API tests against a fake transport |

## Roadmap to the campaign port

The Windows port is the reference: its C# ports of the game logic (battles, Morty stats, world nodes) get
rewritten in C on top of this loop. Game art and data aren't in this repo - a converter will turn the
user's own extracted Unity bundles into `.t3x` sprite sheets and compact data files on the SD card.
Next steps: asset converter, Morty data + battle engine (shared rules with the Windows port), then the
world map, and arena battles against the same server.
