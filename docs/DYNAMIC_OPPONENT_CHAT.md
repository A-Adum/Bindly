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
not competitive rank/MMR. Rank placeholders therefore use an optional HTTPS provider.

Set a production endpoint in `src/net/OpponentRankConfig.h`, or override it while testing:

```powershell
$env:CHATTER_RANK_API_URL="https://your-api.example.com/v1/rocket-league/ranks"
$env:CHATTER_RANK_API_KEY="dev-key-if-your-endpoint-needs-one"
```

Do not ship a privileged secret in the Chatter executable. Prefer a public rate-limited
endpoint or authenticate the endpoint with a per-user/account token in a future backend
revision.

### Request contract

Chatter sends one batch per roster/playlist change:

```json
{
  "playlistId": 11,
  "players": [
    {"primaryId": "Steam|123|0", "name": "PlayerA"},
    {"primaryId": "Epic|456|0", "name": "PlayerB"}
  ]
}
```

If `CHATTER_RANK_API_KEY` is set, Chatter sends it in both `Authorization: Bearer ...`
and `X-API-Key` so a simple proxy can use either convention.

### Response contract

The simplest response is:

```json
{
  "players": [
    {
      "primaryId": "Steam|123|0",
      "tier": 15,
      "division": 1,
      "mmr": 1038,
      "rank": "Diamond III",
      "rankShort": "DIII"
    }
  ]
}
```

The parser also accepts `data.players`, a top-level array, common snake_case field names,
and per-player `playlists`/`skills`/`ranks` arrays. If a tier is returned without a rank
name, Chatter maps Rocket League tier IDs 0..22 to the current rank names.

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
