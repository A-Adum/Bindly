# Smart Chat Rules patch — Chatter(5)

This patch extends a quick-chat slot with an ordered rule list. **Nothing is ever
sent automatically**. The existing controller radial action remains the only
production send path. Rule selection occurs at preview/activation time.

## Using it

1. Open **Quick chats**, edit a slot, and enter one or more **Fallback message variants**.
2. Under **Live opponent target**, select Opponent 1/2/3, Highest ranked, or Lowest ranked when using MMR/rank rules. (Playlist-only rules do not require a target.)
3. Under **Smart Chat Rules**, choose **Add smart rule**. Choose a condition:
   Always, Playlist equals, Rank available, Rank unavailable, MMR at least,
   MMR at most, Rank tier at least, or Rank tier at most.
4. Add the message(s) for that condition. A rule can have up to 8 variants.
   Rules are evaluated from top to bottom; use up/down arrows to change priority.
   Optionally restrict each rule to a playlist using **Only in**.
5. When no rule produces a usable message (for instance, no rank is available),
   the existing fallback variants are used. If those are also unusable, the send
   is blocked as before.

Examples:
- Rank tier at least **22** (Supersonic Legend) -> `SSL and doing that?`
- Rank tier at most **15** (Diamond III or below) -> `Diamond gameplay`
- Rank unavailable -> `Rank pending`
- Fallback variant -> `What a save!`

Rank and MMR information requires the existing optional configured rank provider:
`CHATTER_RANK_API_URL` (HTTPS) and, if needed, `CHATTER_RANK_API_KEY`.
Without that integration, playlist-only rules and the fallback continue to work.
The original Stats API is used for playlist and roster data. This patch does **not**
add an API provider, inject into Rocket League, or auto-send messages.

## Compatibility and installation

Extract the ZIP **over the original Chatter project directory**, preserving folder
paths. Existing profiles and .chatterpack.json files with no `smartRules` key load
as before. Profile/wheel exports retain the new `smartRules` key. The patch does
not contain a compiled EXE; rebuild on Windows with `build-mingw.bat` or CMake.

Build systems updated: CMakeLists.txt, build-mingw.bat. The Windows smoke test was
extended. `tools/test_smart_rules.cpp` can be built on Linux/macOS/Windows against
`src/chat/SmartChatRules.cpp` and `src/config/Model.cpp` for pure rule tests.

## Source format

Slot field `smartRules` is an ordered array of at most 8 objects:

```json
{
  "condition": 6,
  "value": 22,
  "playlistId": 11,
  "messages": ["{name} is SSL"]
}
```

`condition` values: 0 Always, 1 Playlist, 2 RankAvailable,
3 RankUnavailable, 4 MmrAtLeast, 5 MmrAtMost, 6 TierAtLeast,
7 TierAtMost. `value` is the condition threshold; `playlistId=0` means any.

When a rule matches but none of its variants can resolve, the next matching
rule is checked before the original fallback. The selected rule, variant text,
and opponent roster revision are all covered by the preview lock.

## Verification

Pure tests and host-compatible syntax checks pass. The complete Win32 build and
full Windows smoke test were not run in this Linux environment.
