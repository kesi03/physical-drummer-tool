# Physical Drummer patch formats

Two spellings share the `.pd` extension. Readers sniff the content
(first non-whitespace byte `{` ⇒ JSON, `PDPD` magic ⇒ binary), so either
can be imported anywhere and the extension is purely conventional.

## JSON `.pd` (the plugin's default export)

The same object the firmware Editor downloads as a `.json` preset
(`binaryToPresetJson` / EXPORT JSON in `editor/index.html`), saved with
a `.pd` name. Version 1:

```json
{
  "format": "physical-drummer-preset",
  "formatVersion": 1,
  "name": "Designed Kit Example",
  "program": 0,
  "category": 0,
  "controls": {
    "brightness": 0.72, "decay": 0.55, "hardness": 0.7, "body": 0.8,
    "body_q": 0.4, "metallic": 0.4, "humanize": 0.2, "reverb": 0.3,
    "space": 0.5, "width": 0.5, "tune": 0, "transpose": 0
  },
  "master": 0.9,
  "octave": 0,
  "pads": [
    { "kind": 16, "freq": 0, "p1": 0, "p2": 0, "pan": 0.1, "gain": 1.25, "ens": 0,
      "name": "Big Steel Drum",
      "geo": { "shape": 0, "material": 4, "w": 60, "h": 45, "d": 40, "wall": 10,
               "tension": 0.8, "damping": 0.45, "strike": 0.5, "wires": 0.1 } },
    { "kind": 17, "freq": 0, "p1": 0, "p2": 0, "pan": -0.2, "gain": 0.9, "ens": 0,
      "name": "Big Ride",
      "cym": { "profile": 3, "material": 0, "diameter": 52, "thickness": 1.7,
               "bell": 0.7, "wash": 0.35, "strike": 0.65 } }
    /* …16 pads total; kind 0 = factory pad … */
  ]
}
```

Fields:

| Field | Meaning |
| --- | --- |
| `name` | Patch name (≤47 chars) |
| `program` | Base factory program 0–16 (see below) |
| `category` | 0 Drum Kits, 1 Percussion, 2 Keys |
| `controls` | The 12 voice controls, in firmware order semantics |
| `master`, `octave` | Output level (0–1.5) and keyboard octave shift (−2…2) |
| `pads[i].kind` | 0 factory, else instrument kind (table below) |
| `pads[i].freq/p1/p2` | Kind-specific (see the engine header `physical_drummer_impl.h`) |
| `pads[i].pan/gain/ens` | Pan −1…1, level, ensemble amount 0–1 |
| `pads[i].name` | Custom pad title ("" = none) |
| `pads[i].geo` | Only for kind 16: shape/material ids, `w/h/d` cm, `wall` mm, `tension/damping/strike/wires` 0–1 |
| `pads[i].cym` | Only for kind 17: profile/material ids, `diameter` cm, `thickness` mm, `bell/wash/strike` 0–1 |

Readers are tolerant (matching the firmware Editor's `importPresetJson`):
missing fields fall back to the base program's factory patch, aliases
`geometry{width,…}`, `cymbals{profileId,…}`, `level`, `kindId`, `pitch`
for tune, and top-level (un-nested) controls are accepted. Out-of-range
values are clamped exactly like the firmware (`pd_patch_clean`).

Programs: 0 Rock Kit, 1 Jazz Kit, 2 Brush Kit, 3 Latin, 4 Wood Perc,
5 Metal Perc, 6 Salsa, 7 Orchestral (pad programs), 8 Steel Drum,
9 Handpan, 10 Tongue Drum, 11 Marimba, 12 Vibraphone, 13 Tubular Bells,
14 Glockenspiel, 15 Xylophone (keyboard programs), 16 Folk.

Kinds: 0 Factory, 1 Kick, 2 Snare, 3 Clap, 4 Hi-hat closed, 5 Hi-hat
open, 6 Cymbal, 7 Drum skin, 8 Wood, 9 Metal/bar, 10 Shaker, 11 Bar,
12 Membrane drum, 13 Guiro, 14 Whistle, 15 Cuica, 16 Geometry drum,
17 Physical cymbal.

## Binary `.pd` (firmware-native)

Byte-identical to the firmware's `PDPatch` (`patch_manager.h`,
`PD_PATCH_VERSION` 4, 2060 bytes, little-endian, no padding surprises —
every field is 4-byte aligned):

| Offset | Field |
| --- | --- |
| 0 | magic `0x50445044` ("PDPD") |
| 4 | version (≤ 4 accepted; older layouts migrated) |
| 8 | uuid[16] |
| 24 | name[48] |
| 72 | program i32 |
| 76 | ctrl[12] f32 |
| 124 | master f32 |
| 128 | octave f32 |
| 132 | slots[16] × 24 B (`kind u8` + pad + 5×f32) |
| 516 | geo[16] × 40 B (shape, material, 8×f32) |
| 1156 | cym[16] × 28 B (profile, material, 5×f32) |
| 1604 | category i32 |
| 1608 | padNames[16][24] |
| 1992 | ens[16] f32 |
| 2056 | checksum u32 (FNV-1a over all preceding fields, firmware algorithm) |

Current-version files with a bad checksum are rejected; older versions
(1–3) are migrated like the firmware does (category / pad titles /
ensemble defaults filled in) and range-cleaned.

## Firmware compatibility notes

- The device stores user patches as binary `.pd` in
  `patches/user_NNN.pd`; media-folder drops (`patch_import_bytes`) are
  binary-only. Use the plugin's **Export FW** (binary) for those.
- The firmware **Editor** detects JSON by content (`{`), regardless of
  whether the file ends in `.pd` or `.json`
  (`editor/index.html` `importPresetJson`), so a JSON `.pd` uploads
  through the Editor fine and is then saved by the device as a normal
  user patch.
- Converting between spellings: `pdtool convert in.pd out.pd --binary`
  or `--json` (default: flip the input spelling).
