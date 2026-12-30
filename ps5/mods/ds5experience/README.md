# DS5Experience

The DualSense's features in Mario Kart World on the PS5: a mod built into the title beside MKWMP
(`ps5/build/build.sh` passes it with `--plugin`), listed on the overlay's Mods page as **DS5Experience**,
with a tab of its own in the overlay, **DualSense 5**, and the same page under Mods > DS5Experience > Options.

With a DualSense (or a DualSense Edge) in player 1's hands, the page turns these on and off, per player:

| Setting (`mod-settings/DS5Experience.ini`) | What it does | State |
|---|---|---|
| `enabled` | DualSense Experience, the mod's main switch | done |
| `triggers` | (a) R2 resists as you accelerate (FEEDBACK, strength 2 of 8), 4 of 8 off the track | the resistance is done; off the track, and letting go in menus, need the game's state |
| `r2_accel` | R2 accelerates and L2 brakes (L1 still uses items, R1 still hops), so the triggers are felt | done |
| `rumble` | (b) harder rumble on a hit or off the track | next: needs the game's state |
| `speaker_itembox` | (c) item boxes, anyone's, from the controller's speaker | done; the speaker opens on a console, which sounds reach it and how loud is not checked by ear |
| `speaker_items` | (d) items' sounds from the controller's speaker | as above |
| `speaker_all` | Every named sound of the game from the controller's speaker instead of the TV: music, voices and effects, (c) and (d) included, mono and dry (taken per voice, before the game's echoes and limiters), at half level with a soft limiter (`SPK_ALL_GAIN`, `spk_soft`) (their rows show on and greyed out while it is on, their own values kept) | as above; off by default |

Without a DualSense the page only says to connect one. Everything is on by default but `r2_accel`, as it changes the
game's own buttons (L2 uses items there), and `speaker_all`, as it takes the whole sound off the TV.

The speaker's sounds are picked by name: the runtime's `audio` extension (`port/runtime/plugin/mkw_audio.h`) knows
which sound each of the game's voices plays, and the mod asks for three routes in `src/speaker_ps5.c`:

- item boxes: `SE_Obj_ItemBox_Break_*` (yours `Human`, another racer's `Other`), the food boxes, the item panels, the
  item car's drop, and your item roulette (`SE_UI_ItemRoulette_*`, `SE_UI_Roulette_*`);
- items: `SE_Item_*`, `SE_ItemFeather_*`, `SE_Hit_Item_*`, `SE_Driver_ItemThrow*`, `SE_Collide_Item_*`,
  `Ap_Land_Item_*`, `SE_UI_ItemAlarm*`, without the Super Star's music (`SE_Item_Star_BGM_*`);
- all sounds: `*`, every other named sound. A voice belongs to the first route that takes it, so this one is added last
  and "all sounds" moves the three routes together. Voices the runtime cannot name (its "untagged" category) are in no
  route and stay on the TV.

A route that is on is moved: its sounds leave the TV and play on the controller, at the level the game gave them
(distance, the effects and master volumes). When the speaker cannot open they stay on the TV.

| File | What it is |
|---|---|
| `builtin-plugin.json` | How `port/tools/build/build.py --plugin` builds it into the title |
| `src/plugin.c` | `mkw_plugin_init`: the settings, the pad filter (the R2/L2 layout), the worker thread that finds the controller and sends R2's effect; `mkw_ui_init` |
| `src/ui.c` | The tab and the options page (`mkw_ui.h`) |
| `src/ds5.h` | The shared state: settings and detection |
| `src/triggers.h` | What R2 does, pure (tested) |
| `src/pad.h`, `src/pad_ps5.c` | Player 1's DualSense through libScePad: `scePadGetControllerInformation`, `scePadSetTriggerEffect` (layouts and sources in the file) |
| `src/pad_none.c` | Elsewhere: no DualSense |
| `src/speaker.h`, `src/speaker_ps5.c` | The item boxes' and items' sounds on the controller's speaker: the three routes, the pad-speaker port (`sceAudioOutOpen` type 4) and the thread that feeds it |
| `src/speaker_mix.h` | Between the renderer and the speaker, pure (tested): each route's FIFO with its priming, the 16-bit samples |
| `src/speaker_none.c` | Elsewhere: no speaker, the sounds stay where they are |
| `i18n/*.json` | The texts (en, pt-BR, pt, es; other languages read en.json), staged to `mods/DS5Experience/i18n` |
| `tests/test_triggers.c` | `triggers.h`'s rules, on any machine (the command is in the file) |
| `tests/test_speaker_mix.c` | `speaker_mix.h`'s FIFO and samples, on any machine |

Player 1 only for now: the runtime opens one controller per signed-in user (`port/runtime/platform/sdl_ps5.c`) and the
mod finds player 1's with `scePadGetHandle` for the user who started the title.

The log (`logs/mkw.log`) has `ds5:` lines with what the controller reported, the first result of
`scePadSetTriggerEffect`, the speaker's routes and whether its port opened, and `audio: route` lines from the runtime:
read them after a first run on a console.
