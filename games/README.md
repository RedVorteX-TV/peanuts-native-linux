# Extra game profiles

Game profiles that upstream Peanuts Native does not have yet. CI copies each folder here into the engine's `dm/games/` and adds the game to
`peanuts/games.json` (scripts/patch_upstream.py `extra_games`). A folder upstream already has is left to upstream's.

| Game | Title ID | Builds | From |
|---|---|---|---|
| STAR OCEAN First Departure R | `0100EBF00E702000` | v0 (base game) | [Sparus42/peanuts-native](https://github.com/Sparus42/peanuts-native) (GPL-3.0-or-later), tested on an AYN Thor there |
| Umineko no Naku Koro ni Saku ~Nekobako to Musou no Koukyoukyoku~ | `01006A300BA2C000` | update v196608 | [Sparus42/peanuts-native](https://github.com/Sparus42/peanuts-native) (GPL-3.0-or-later), tested on an AYN Thor there |

Each folder's README.md says what was found, what is guessed and what is still open.
