# OpenJKDF2 Roleplay Mod — Player & Mapper Guide

An **OpenJKDF2-native Roleplay Mod** for *Star Wars Jedi Knight: Dark Forces II* (JKDF2) and *Mysteries of the Sith* (MotS), built to work **out of the box in both browser WebAssembly (`jkweb`) and native desktop builds on unmodified classic multiplayer roleplay maps** — including **Drazen Isle** (`town.gob`), **Dralloc Hotel & Casino** (`DRALHOTL.GOB`), **Caesar's Palace** (`caesars.gob`), **Jedi's High School**, **JKLE HQ** (`JKLEHQ.gob`), **JKrpg – Barons Hed**, and **Manticeville RPG** — without clobbering map-bundled `kyle.cog` scripts or editing `.jkl` files.

---

## 1. Architecture, Compatibility & Zero-Upload Browser Support

### Non-Invasive Engine Design
The engine changes are strictly additive and non-breaking. On jediknight.zone the whole subsystem is the host's choice: it runs only in a multiplayer game whose host ticked **Roleplay animations & actions** on Host > Advanced (off by default), and then for everyone in that game. Anywhere else nothing of it runs:
- **Zero-upload animations in browser WASM & native builds:** All 16 custom `3do\key\rp_*.key` animations for the stock 18-node `ky.3do` skeleton are embedded directly in `embeddedResource_aFiles` (`mods/roleplay/3do/key/rp_*.key` -> `3do/key/rp_*.key`) and preloaded deterministically into reserved static-world slots (`0x8000 | idx`). Browser players only upload their retail `JK1.GOB` / `Res2.gob` (plus any map GOB such as `town.gob` or `caesars.gob`) — sitting on chairs, sleeping on beds, seated gunplay (`rp_sit_armed.key`), and all 15 poses/emotes work immediately without uploading a separate `rp_mod.gob`.
- **Unchanged wire protocol & save format:** Zero new DSS packet IDs are added (`enum DSS_ID` is untouched). RP chat (`/me`, `/say`, `/ooc`, `/roll`, `/pa`) rides standard `DSS_CHAT` (`arg1 = -1` raw text, integrated with the browser room message log), and poses replicate over standard `DSS_PLAYKEY` (`0x8000 | idx`) across both peers and `#watch` spectators. Before writing any `.jks` savegame, `jkRoleplay_BeforeSave()` stands the player up and restores sector lighting so save files stay 100% vanilla-compatible.
- **Unchanged stock gameplay, map scripts & JKWeb Duels:**
  - Vanilla `SITH_SURFACE_COG_LINKED` and `SITH_TF_CAPTURED` doors, switches, casino consoles, Drazen Isle's custom `kyle.cog` and secret sliding bed (`#79`), and JKLE HQ's 8 COG-wired council chairs (`#108–115`) always execute first untouched.
  - During an active JKWeb consensual saber duel (`sithDuelCombat_Phase != 0`) or `#watch` spectator view (`stdComm_WSRelay_bViewer`), roleplay poses, holstering, orbit camera, walk slowdown, and damage overrides automatically step aside.
  - In multiplayer rooms, world-altering slash commands (`/peace`, `/spawnprop`, `/delprop`, `/lock`, `/unlock`) are restricted to the room host (`sithNet_isServer`), preventing invincibility or unsynced collider exploits in public FFA matches.
- **Cross-play with unmodified clients:** RP chat lines (`/me`, `/ooc`, `/roll`, `/pa`), positions, and seated blaster projectiles (`DSS_FIRE`) work cleanly across all peers; unmodified clients whose `sithKeyFrame_GetByIdx()` returns `NULL` on unknown static `rp_*.key` indices safely ignore the animation packet without crashing.

### Quick Setup & Runtime Controls
- **Turning it on:** the host ticks **Roleplay animations & actions** on Host > Advanced (saved as `bRoleplay`). It travels to every game that joins as bit `0x800000` of the session's mode flags (`JKRP_MULTIMODEFLAG_ROLEPLAY`); the join screen shows "Roleplay on" and the room's Info shows Roleplay: On. All 16 `rp_*.key` animations are built in either way.
- **Where it's off:** a roleplay command (`/sit`, `/me`, `rp_*` ...) only says "Roleplay is off here" to the player who typed it; any other `/` line goes on as before. There is no per-player `rp_enabled` any more. Toggle HUD interaction prompts via `rp_hud_prompts 0`, or auto-3rd-person camera switching via `rp_auto_thirdperson 0`.
- **Quick-bind conflict-free RP hotkeys:** Press `T` (chat) and type `/rpbinds` (or open the Quake console with `~` and type `rp_binds`). All 9 default keys (`N, B, M, H, P, J, I, L, U`) avoid default JK and JKWeb controls — leaving `K` free for Private Saber Duels, `X` for Jump, `Z` for Secondary Fire, `V` for Mouse Look, and `WASD` untouched.
- **Optional Mapper Toolkit GOB (`mods/roleplay/rp_mod.gob`):** Mappers authoring custom levels with the 6 companion `cog/rp_*.cog` scripts can package `rp_mod.gob` via `python3 mods/roleplay/build_rp_gob.py`.
- **Reconfiguring existing CMake build trees:** Because `CMakeLists.txt` discovers `src/*/*.c` via `file(GLOB ...)`, run `cmake -B <build_dir>` once when pulling `src/Gameplay/jkRoleplay*.c` into an existing build folder.

---

## 2. Universal Activate-to-Sit & Activate-to-Sleep

Walk up to almost any chair, sofa, couch, bench, barstool, toilet, bed, or elevated ledge on **any unmodified JKDF2 map** and press **`Activate` (`Space`)**:

- **Zero-Hardcoding Geoset-0 Furniture Solver:** Inspects the 3DO's Geoset-0 mesh & hierarchy bounds automatically:
  - Finds exact seat/mattress height from the largest upward-facing horizontal polygon (`fn.z > 0.90`).
  - Fixes off-center JED-exported 3DO origins automatically (such as Caesar's Palace `couch.3do` and `chair.3do` or Drazen Isle `comchair1.3do`).
  - Auto-detects backrest/headboard orientation from the upper-35% vertex centroid — getting **both** LucasArts stock `-Y`-facing chairs (`sofa.3do`, `chair3.3do`, `chair3m.3do`, `chr4.3do`, `chair2.3do`, `toilet2.3do`) **and** custom JED `+Y`-facing furniture (`couch.3do`, `chair.3do`, `comchair1.3do`, `cumfychair.3do`) right without per-map tables, with automatic knee clearance on deep couches.
  - **Multi-Seat Benches & Couches:** On wide furniture (`> 0.22 JKU`, such as `sofa.3do`, `caesars:couch.3do`, and `drazen:bench.3do`), projects your approach/aim point onto the long axis so multiple players can sit side-by-side.
  - **Beds:** Aligns your head smoothly onto the pillow (`+Y` on stock `bed.3do`) with torso head-pitch bending disabled so your back rests flush on the mattress.
- **Weapon-Aware Seated Gunplay & ±90° Upper-Body Swivel:**
  - Sitting with **Fists (`1`)**, **Lightsaber (`0`)**, or **Holstered (`/holster`)** plays relaxed full-body `rp_sit.key` (hands resting on thighs).
  - Sitting with any **gun/ranged weapon (`2`–`9`)** equipped — or pressing `2`–`9` while already seated — dynamically swaps to lower-body-only `rp_sit_armed.key` (`TYPE 0x0070`, priority `2`/`6`) layered beneath stock `kystand2.key` and `kyfire.key` / `kyfirebg.key`, letting you draw, aim, and fire cleanly from any chair, sofa, bench, or ledge without standing up! Pressing `1` (Fists) or `/holster` relaxes back to `rp_sit.key`.
  - Moving the mouse or turn keys while seated (when Orbit Camera is off) smoothly swivels your upper body ±90° (`headPYR.y` split 75% torso / 25% neck), rotating both 1st/3rd-person cameras and projectile aim rays cleanly in sync.
- **World-Architecture Elevated Ledge Fallback:** Activating a non-COG-linked upward surface elevated `0.032–0.110 JKU` above your standing floor with clear headroom sits you on cleaved stone benches, booths, and counters (such as Drazen's plaza benches and Barons Hed's cleaved benches).
- **Strict Activate Precedence:**
  - If already seated/sleeping/posing, pressing **`Activate`**, **Jump**, or **any movement key** cleanly stands you up at your saved safe `exitPos` and restores your prior camera, collision, and eye offset.
  - Vanilla COG-linked surfaces and captured doors/elevators/switches/movers (`moveType == SITH_MT_PATH` with `numFrames > 0`) ALWAYS execute first — preserving Drazen Isle's secret sliding bed (`#79` in `sec=1135`), hotel doors, security cameras, wardrobes, and Caesar's/Dralloc casino machines.
  - **Toilet Bonus:** Captured toilets (`toilet2.3do` / `soundpot` / `toilet` / `shitter` wired to `wavcons.cog` in Dralloc Hotel & Caesar's Palace) let you sit cleanly on Activate and trigger their flush sound when you stand up.

### Iconic RP Map Highlights
| Map | File | Works Out-of-the-Box |
| :--- | :--- | :--- |
| **Drazen Isle** | `town.gob` (`jkl/town.jkl`) | Cafe & Gaming Lounge `minichair3`, Resort Lounge `sofa`, Town Square multi-seat `bench`, Resort Hotel `bed`s, Boat Captain `comchair1`, cleaved plaza benches, `/time night` ("Drazen Isle at Night"), while preserving custom `kyle.cog` and secret sliding bed `#79`. |
| **Dralloc Hotel & Casino** | `DRALHOTL.GOB` (`jkl/dralhotl.jkl`) | Main Lobby `sofa`s, Casino Bar `barstool`s, Restaurant `chair04`, 6 Guest Room `bed`s, Penthouse double `bed`s, and `soundpot` toilets (sit + stand-up flush). |
| **Caesar's Palace** | `caesars.gob` (`jkl/caesars.jkl`) | Rooftop VIP multi-seat `couch`es (off-center origin + `-Y` backrest), Restaurant `chair3`, Lounge `chair04`, VIP custom `chair`, Hotel Suite & Master Suite `bed`s, and restroom stall `toilet`s. |
| **JKLE HQ** | `JKLEHQ.gob` (`jkl/jklehq.jkl`) | All 22+ unwired furniture items including Bridge `captchair.3do`, Dormitory `chair2.3do`, `chair04`, `chair3`, and `bed`s (relaxed with fists, armed ±90° gunplay with guns) while leaving SM Sith Lord's 8 COG-wired council chairs (`#108–115`, `sit_chair_cli.cog`) untouched. |

---

## 3. Slash Commands (`/cmd`) & Console Commands (`rp_*`)

Type `/command` in **in-game chat (`T`)**, **browser touch chat**, or the **Quake console (`~`)** (where `rp_*` commands and CVARs also run locally without leaking to multiplayer public chat).

### Poses & Emotes
| Chat Slash Command | Console Command | Description |
| :--- | :--- | :--- |
| `/sit` | `rp_sit` | Sit on the nearest chair/sofa/bench/ledge in front of you, or fall back to sitting cross-legged on the ground. |
| `/sitground` | `rp_sitground` | Sit cross-legged directly on the floor (`rp_sitground.key`). |
| `/sleep` | `rp_sleep` | Lie down supine on a nearby bed or directly on the ground (`rp_sleep.key`). |
| `/stand` | `rp_stand` | Stand up cleanly from any locked pose/emote. |
| `/emote <name>` | `rp_emote <name>` | Play any emote by name (`bow`, `wave`, `salute`, `drink`, `smoke`, `cheer`, `clap`, `dance`, `meditate`, `kneel`, `lean`, `surrender`, `sitground`, `sit`, `sleep`). |
| `/bow`, `/wave`, `/salute`, `/drink`, `/smoke`, `/cheer`, `/clap` | `rp_emote <name>` | One-shot emote shortcuts. Upper-body emotes (`wave`, `salute`, `drink`, `smoke`, `cheer`, `clap`) layer seamlessly **while seated** on chairs or barstools! |
| `/dance`, `/meditate`, `/kneel`, `/lean`, `/surrender` | `rp_emote <name>` | Persistent/looping full-body RP pose shortcuts (break on movement, Jump, or `/stand`). |

### Roleplay Chat, Dice & Identity
| Chat Slash Command | Console Command | Description |
| :--- | :--- | :--- |
| `/me <action>` | `rp_me <action>` | Third-person narrative action (`* <RPName> <action> *`), broadcast via `DSS_CHAT` (`arg1=-1`). |
| `/say <text>` | `rp_say <text>` | In-character speech (`<RPName> says: "<text>"`). |
| `/w <player name>: <text>` / `/whisper <player name>: <text>` | `rp_whisper <player name>: <text>` | Send a whisper to one connected player using their in-game name. Names containing spaces are supported. |
| `/shout <text>` | `rp_shout <text>` | Wide-area shout (`[Shout] <RPName> shouts: "<text>"`). |
| `/ooc <text>` | `rp_ooc <text>` | Out-of-character chat (`[OOC] <RPName>: <text>`). |
| `/pa <text>` | `rp_pa <text>` | Drazen-style Public Announcement broadcast (`[PA] <RPName>: <text>`). |
| `/roll [NdM[+K]]` | `rp_roll [expr]` | Tabletop RP dice roller: `/roll` (1d20), `/roll 100` (1d100), `/roll 2d6`, `/roll 3d8+2`. |
| `/rpname <name>` | `rp_name <name>` | Set your persisted In-Character display name (`rp_name` CVAR; use `/rpname` to preserve mixed case). |
| `/rptitle <title>` | `rp_title <title>` | Set an optional role/title badge (e.g., `Bartender`, `Mayor`, `Jedi Master`; `/rptitle clear` to clear). |

### Stance, Immersion, Camera & World Tools
| Chat Slash Command | Console Command | Description |
| :--- | :--- | :--- |
| `/walk` | `rp_walk` | Toggle persistent RP walk speed (0.45× gait even when Always Run is enabled). |
| `/holster` | `rp_holster` | Toggle weapon holster: disables active lightsaber blade, hides POV & world weapon mesh, switches to unarmed stance, and blocks firing until unholstered or weapon select `1`–`9`. |
| `/peace` | `rp_peace` | Toggle pacifist / safe-zone damage immunity (singleplayer or room host in MP). |
| `/cam` / `/orbit` | `rp_cam` | Toggle 3rd-person mouse-orbit camera around your character (`+`/`-` to zoom). |
| `/photo` | `rp_photo` | Toggle HUD & RP prompts visibility for clean screenshots. |
| `/lock` / `/unlock` | `rp_lock` / `rp_unlock` | Lock or unlock a nearby door (singleplayer or room host in MP). |
| `/knock` | `rp_knock` | Knock on a door with audible/narrative feedback (`* <RPName> knocks on the door. *`). |
| `/skin [name\|next\|list]` | `rp_skin [...]` | Cycle through `misc/models.dat` multiplayer skins or switch to a named `ky*.3do` live in-game. |
| `/credits` | `rp_credits` | Display your persisted RP credit balance. |
| `/pay <name> <amount>` | `rp_pay <name> <amt>` | Reports that transfers are unavailable. Each peer stores its own wallet, so this command leaves both balances intact. |
| `/givecredits <amount>` | `rp_givecredits <amt>` | Adjust/grant credits (sandbox economy helper). |
| `/time <preset\|0..24\|reset>` | `rp_time <arg>` | Real-time Day/Night ambient & tint controller (`dawn`, `day`, `dusk`, `night`, hour `0..24`, or `reset` to restore original level lighting). |
| `/spawnprop <type\|list>` | `rp_spawnprop <type>` | Spawn furniture/props (`chair`, `sofa`, `bed`, `barstool`, `bench`, `table`, or loaded template) in front of you (SP or room host in MP). |
| `/delprop` | `rp_delprop` | Delete the last spawned RP prop (SP or room host in MP). |
| `/rpbinds` | `rp_binds` | Apply conflict-free default RP single-key hotkeys (saved to `openjkdf2_binds.json`). |
| `/rphelp` | `rp_help` | Print the in-game RP command quick reference. |

---

## 4. Conflict-Free Default Hotkeys (`rp_binds.cfg`)

Running `/rpbinds` (or `rp_binds` in console) sets the nine shortcuts listed in [`mods/roleplay/rp_binds.cfg`](../mods/roleplay/rp_binds.cfg) without touching WASD, `K` (JKWeb Duel), `X` (Jump), `Z` (Fire2), or `V` (Mouse Look). These keys are free in the stock layout. Running the command replaces any custom console bindings you assigned to them.

| Key | Command | Action |
| :---: | :--- | :--- |
| **`Space`** *(stock)* | `Activate` | Context-aware Sit on Chair/Sofa/Bench/Ledge or Sleep on Bed (press again or move to stand up) |
| **`N`** | `rp_sit` | Sit on nearby furniture or cross-legged on ground |
| **`B`** | `rp_sleep` | Lie down on nearby bed or ground |
| **`M`** | `rp_walk` | Toggle persistent RP walk speed |
| **`H`** | `rp_holster` | Toggle weapon holster / unarmed stance |
| **`P`** | `rp_cam` | Toggle 3rd-person orbit camera |
| **`J`** | `rp_emote bow` | Respectful Jedi bow |
| **`I`** | `rp_emote meditate` | Lotus meditation pose |
| **`L`** | `rp_emote dance` | Cantina dance loop |
| **`U`** | `rp_emote wave` | Friendly wave (layers cleanly while seated!) |

---

## 5. Custom `.KEY` Animation Suite (`3do\key\rp_*.key`)

All 16 animations target the stock **18-node `ky.3do` hierarchy** (nodes `0..17`) and work across all **28 stock `misc/models.dat` player skins**:

- **Lower-Body Layered Armed Sit (`TYPE 0x0070`, Priority `2` / HighPri `6`, Flag `0x04`):**
  - `3do\key\rp_sit_armed.key` — Keys only root/hip/leg nodes (`0, 2, 3, 4, 8, 9, 10, 14`) at `SIT_HIP_BOTTOM_Z = -0.040 JKU`, leaving `node 1`, `k_torso`, arms, neck, and head free for stock `kystand2.key`, `kydrawgn.key`, and `kyfire.key`/`kyfirebg.key` so seated players can aim ±90° and fire guns on a single `SithThing` with zero waist gap or leg pop.
- **Full-Body Poses & Emotes (`TYPE 0xFFFF`, Priority `4` / HighPri `6`):**
  - `rp_sit.key`, `rp_sitground.key`, `rp_sleep.key`, `rp_meditate.key` (loop), `rp_kneel.key`, `rp_lean.key`, `rp_dance.key` (loop), `rp_surrender.key`, `rp_bow.key` (one-shot).
- **Upper-Body Layered Emotes (`TYPE 0x000F`, Priority `5` / HighPri `7`, Flag `0x28`):**
  - `rp_wave.key`, `rp_salute.key`, `rp_drink.key`, `rp_smoke.key`, `rp_cheer.key`, `rp_clap.key` — animate upper-body joints only so they layer seamlessly over `rp_sit.key` while seated.

---

## 6. OpenJKDF2 Native RP COG Verbs & Mapper Toolkit

Mappers building custom OpenJKDF2 RP levels can call 13 native verbs from COG scripts:

| Verb Signature | Returns / Semantics |
| :--- | :--- |
| `int rpGetPose(thing player)` | Active pose ID: `0=NONE`, `1=SIT`, `2=SITGROUND`, `3=SLEEP`, `4=MEDITATE`, `5=KNEEL`, `6=LEAN`, `7=DANCE`, `8=SURRENDER`, `9=EMOTE`. |
| `int rpSetPose(thing player, int poseId)` | Places `player` into pose `poseId` (`0..8`; `0` stands up). Returns `1` on success. |
| `int rpPlayEmote(thing player, int emoteId)` | Plays emote `1..15` (`bow`, `wave`, `salute`, `drink`, `smoke`, `cheer`, `clap`, `dance`, `meditate`, `kneel`, `lean`, `surrender`, `sitground`, `sit`, `sleep`). |
| `int rpSitOnThing(thing player, thing target)` | Runs the Geoset-0 solver on `target`, saves safe `exitPos`/camera state, snaps `player`, and enters `SIT` or `SLEEP`. |
| `int rpStandUp(thing player)` | Cleanly stands `player` up to saved `exitPos` and restores camera/physics. |
| `int rpIsHolstered(thing player)` / `void rpSetHolster(thing player, int state)` | Query or set weapon holster state. |
| `int rpIsWalking(thing player)` / `void rpSetWalk(thing player, int state)` | Query or set RP walk speed mode. |
| `int rpGetCredits(thing player)` / `int rpAddCredits(thing player, int delta)` | Per-player RP credit wallet access (isolates remote MP peers from host wallet). |
| `void rpSetTimeOfDay(flex hour)` | Real-time day/night lighting for `hour` in `[0.0, 24.0]` (`< 0.0` resets to map default). |
| `void rpSetPeaceMode(int enabled)` | Enables (`1`) or disables (`0`) safe-zone damage immunity. |

Six ready-to-use toolkit COGs are provided in [`mods/roleplay/cog/`](../mods/roleplay/cog/) (`rp_jukebox.cog`, `rp_wardrobe.cog`, `rp_furniture.cog`, `rp_hotel_door.cog`, `rp_bartender.cog`, `rp_safezone.cog`) and can be packed into `mods/roleplay/rp_mod.gob` via `python3 mods/roleplay/build_rp_gob.py`.
