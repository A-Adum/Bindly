# Chatter — opponent chat hotfix (apply after Smart Chat Rules)

## What was broken

The local Rocket League Stats API's TCP stream can encode `Data` as a JSON
**string** containing a second JSON object. `OpponentContext::ProcessPacket`
previously required `Data` to be an object, silently dropping all such
`UpdateState` messages and never filling the opponent roster. Opponent 1/2/3
and name placeholders then had nothing to resolve. The socket could still
report "connected," making this difficult to diagnose.

The patch now decodes both representations, shows a useful blocked reason
inside the radial wheel, and exposes separate Stats API / rank provider
statuses in the internal test page and exported diagnostics. All sends still
require the user's explicit radial selection. Existing messages, configs,
and rule ordering are unchanged.

## Required setup on each Rocket League installation

Rocket League disables the Stats API by default. With the **game closed**,
open `<Rocket League install>\TAGame\Config\TAStatsAPI.ini`, or create
`DefaultStatsAPI.ini` in the same directory if `TAStatsAPI.ini` doesn't exist.
Ensure the `[TAGame.MatchStatsExporter_TA]` section contains:

```ini
[TAGame.MatchStatsExporter_TA]
Port=49123
PacketSendRate=10
```

Restart Rocket League **after** saving. Chatter connects to `127.0.0.1:49123`
by default (override with `CHATTER_STATS_API_PORT` when using a custom port).
The API streams gameplay data only during an active match; menu, freeplay,
or saved replay may not provide an opponent roster.

In Chatter open **Internal Test Bench → LIVE OPPONENT DATA** while a match is
running. Expected: Stats API `connected`, Team `0` or `1`, and Opponents `1+`
in an opponent match. The message slot must target **Opponent 1/2/3** for
`{name}` and `{player}` to resolve.

## IMPORTANT: opponent ranks / MMR are a separate service

The *game's local Stats API does not provide opponent MMR or rank*. Chatter
looks ranks up per opponent ID through a PsyNet skill proxy; stock builds use the
public mmr-api-v2 instance (see [DYNAMIC_OPPONENT_CHAT.md](DYNAMIC_OPPONENT_CHAT.md#2-rank-provider)).

If the proxy is unreachable or does not know a player:
- `{name}` with **Opponent 1/2/3** can work when roster data is present.
- `{rank}`, `{rank_short}`, `{rank_full}`, `{division}`, `{mmr}`, rank/MMR rules,
  and **Highest/Lowest ranked** targeting cannot resolve actual opponent ranks.
- Add a **literal fallback message** to rank-based rule slots if you want the
  activation to produce some non-rank-dependent text instead of being blocked.
- Never substitute fake ranks or send unresolved placeholders.

## Installation

Extract `Chatter-Opponent-Chat-HOTFIX.zip` over your **already Smart Chat Rules
patched** Chatter project directory. Rebuild with `build-mingw.bat`; exit
Chatter from the tray before rebuilding. Your profiles in `%APPDATA%\Chatter`
are unchanged.

The ZIP is a source patch, not a compiled Windows EXE. This environment can
run the platform-neutral parser tests, but cannot compile/test the full Windows
app or inspect the user's live Rocket League telemetry.
