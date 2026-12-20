# Dynamic Opponent Chats

Dynamic Opponent Chats keep Chatter's existing manual send model, but allow a slot to
resolve data from the current Rocket League opponent when the radial sector is selected.
Nothing is sent automatically and Chatter still does not inject into or read game memory.

## 1. Rocket League Stats API

Chatter connects to the documented local TCP Stats API on `127.0.0.1:49123` by default.
Rocket League must have the Stats API enabled with a non-zero `PacketSendRate` before the
game starts. A small rate such as 2-5 packets/sec is enough for roster targeting.

Example `TAGame/Config/TAStatsAPI.ini` section:

```ini
[TAGame.MatchStatsExporter_TA]
PacketSendRate=5
Port=49123
WebPort=49124
```

For development, a different TCP port can be selected with `CHATTER_STATS_API_PORT`.

## 2. Rank provider

The official local Stats API supplies display names, `PrimaryId`, team and playlist, but
not competitive rank/MMR. Chatter looks each opponent up by `PrimaryId` through a PsyNet
skill proxy implementing [mmr-api-v2](https://github.com/kalilamodow/mmr-api-v2)'s skill
route. Stock builds use the public instance `https://mmr.kmdw.dev/get-skills`
(`src/net/OpponentRankConfig.h`). It is a third-party service: opponents' platform ids are
sent to it, and ranks stay empty if it is down.

To use your own instance (it needs an **alt** Epic account signed in; Rocket League allows
one connection per account), point Chatter at it and fully restart Chatter:

```powershell
$env:CHATTER_RANK_API_URL="https://your-host.example.com/get-skills"
$env:CHATTER_RANK_API_KEY="optional-bearer-token"
```

Do not ship a privileged secret in the Chatter executable.

### Contract

One request per opponent when the roster or playlist changes. Results are cached for 10
minutes (failures are retried after 1 minute), so a rematch costs nothing:

```text
GET <endpoint>?playerId=Steam%7C76561198067659334%7C0
```

```json
{"playlists": [{"id": 11, "mmr": 1785, "tier": 21, "division": 1}]}
```

`tier` is Rocket League's tier id (0 Unranked .. 22 Supersonic Legend) and `division` is
0..3. Chatter picks the entry for the current playlist; casual playlists use their ranked
counterpart (Casual 2v2 shows Ranked 2v2), and modes without one (Private Match, Training)
show no rank. A player with no entry has never played that playlist and has no rank.

## 3. Slot templates

Open a quick-chat slot and choose **Live Opponent Target**. Available targets:

- Opponent 1 / 2 / 3
- Lowest-ranked opponent
- Highest-ranked opponent

Available placeholders:

- `{name}` / `{player}`
- `{rank}`
- `{rank_short}`
- `{rank_full}` (rank + division)
- `{division}`
- `{mmr}`
- `{playlist}`
- `{platform}`

Examples:

```text
{name}, you're {rank_short} talking like that?
{mmr} MMR and that confident is crazy
{name} is {rank_full} btw
```

The radial preview locks the fully-expanded message. If the live roster/rank revision
changes before release, Chatter resolves a new preview instead of silently sending a
different player's name/rank.
