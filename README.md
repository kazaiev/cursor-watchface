# cursor

a minimal, console-inspired watchface for the pebble time 2 (emery).

green phosphor (configurable) on black. monospace bold time with a trailing underscore
that walks left eating each character on every minute change, then
types the new time back in. small monospace light date below.

```
    22:41_

  wed  3 jun
```

## build & run

requires the [pebble sdk](https://developer.repebble.com/sdk/) 4.9.x
or newer with the `emery` target installed.

```sh
pebble build
pebble install --emulator emery     # desktop emulator
pebble install --phone <phone-ip>   # paired time 2 via the Pebble app
```

emulator + phone-bridge install both go through the same `pebble`
cli; the phone variant needs the Pebble phone app's Developer
Connection enabled (Settings -> Developer Connection).

## structure

- `package.json` - watchapp manifest, font resources, target platform
- `src/c/cursor.c` - the whole face (one file, ~150 lines)
- `resources/fonts/` - JetBrains Mono Bold + Light TTFs; trimmed at
  build time via `characterRegex` to just the glyphs the face uses
  (digits, colon, underscore for the time; lowercase + digits for
  the date)

## tuning knobs in `src/c/cursor.c`

- `ANIM_FRAME_MS` - milliseconds per erase/type frame (default 120,
  ~1.3s total animation per minute change). drop to 80 for snappy,
  bump to 200+ for theatrical.
- font sizes in `package.json` (`FONT_MONO_BOLD_44` etc.) - the
  numeric suffix is the point size used at compile time. resize
  there if you change the layout.

## memory

- ~9 KB resources (fonts trimmed to glyphs in use)
- ~1.5 KB RAM footprint
- 128 KB heap mostly empty - plenty of headroom for next features

## what next (open ideas)

- boot-up sequence: first render types in from blank, like a shell
  waking up
- second-tick cursor blink (with battery-cost caveat)
- bottom status row: `[bat 87%] [bt ●]` minimal glance band
- alternate formats: 12h with `am/pm`, seconds, bracketed `[hh:mm]`
