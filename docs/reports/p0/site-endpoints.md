# P0-E3 Site Endpoints & Launch Discrepancy Report

> **Executor: `A→O` (Agent sampled real IGN RGE ALTI 1 m terrain & prepared printable map pack; Owner to confirm with local pilot for `X1` and record answers).**
> Per [AGENTS.md §7](../../../AGENTS.md#7-data-privacy-and-the-network), this report contains **no** pilot names, contact details, or raw private IGC tracks.

| Field | Value |
|---|---|
| Site | La Romanière – Barres Rouges (Eyguières, Bouches-du-Rhône, France) |
| Report status | `pending evidence` (agent sampling complete; awaiting X1 local pilot confirmation) |
| Date | 2026-12-19 |
| Terrain source | IGN RGE ALTI 1 m (MNT) (acquired 2026-12-19T14:52:02Z) |
| Site frame | Local Transverse Mercator centred on FFVL 1875 (`43.7021, 4.9854`), `z` = NGF-IGN69 (`EPSG:5720`), see [ADR-0003](../../decisions/0003-site-frame-and-vertical-datum.md) |
| Reproduction command | `uv run python -m tools.site_pipeline.endpoint_report --site-dir sites/romaniere-barres-rouges --out-report docs/reports/p0/site-endpoints.md --out-map build/demo/pilot_map_pack.png` |

---

## 1. Reference Coordinates & Excluded Records

Checked against [general-design.md §5.1](../../design/general-design.md#site-priorities):

- **Included FFVL records**:
  - Launch: **FFVL 1875** (`43.7021, 4.9854`, reported elevation **251 m**)
  - Landing: **FFVL 1876** (`43.6958, 4.9867`, reported elevation **109 m**)
- **Secondary elevation reading**:
  - **Syride Barres Rouges**: reported launch elevation **260 m** (+9 m above FFVL 1875)
- **Explicitly excluded records**:
  - Historic Romanière FFVL record **432** — excluded.
  - Planfait landing FFVL record **1159** — excluded (belongs to Planfait).

---

## 2. Terrain Model Sampling Results (Agent)

| Point | Source | WGS84 Lat (°) | WGS84 Lon (°) | Site Frame `x` East (m) | Site Frame `y` North (m) | Published Elevation (m) | Sampled Terrain `z` (m) | Delta `z - published` (m) | Local Slope / Aspect |
|---|---|---|---|---|---|---|---|---|---|
| Launch (FFVL 1875) | FFVL 1875 | 43.7021 | 4.9854 | 0.00 | 0.00 | 251.0 | **251.16** | `+0.16` | 19.8° facing 270° |
| Launch (Syride ref) | Syride page | 43.7021 | 4.9854 | 0.00 | 0.00 | 260.0 | **251.16** | `-8.84` | 9 m discrepancy vs FFVL; crest within 50 m reaches 265.3 m |
| Landing (FFVL 1876) | FFVL 1876 | 43.6958 | 4.9867 | 104.80 | -699.97 | 109.0 | **109.76** | `+0.76` | 5.1° facing 180° |

### Elevation Range Around Launch 1875
- Radius `25 m`: min **240.60 m**, max **260.04 m** (span 19.44 m)
- Radius `50 m`: min **228.80 m**, max **265.30 m** (span 36.50 m)
- Radius `100 m`: min **204.33 m**, max **270.88 m** (span 66.55 m)
- **Horizontal distance (Launch 1875 → Landing 1876)**: 707.8 m; **elevation drop**: 141.40 m (glide ratio ~5.01:1)
- **Horizontal round-trip accuracy check (E2)**: max error `0.000000 m` (threshold: `< 0.1 m` — **PASS**)

**Preliminary interpretation of the 251 m vs 260 m discrepancy**: At the exact FFVL 1875 coordinates (`43.7021, 4.9854`), IGN RGE ALTI 1 m gives **251.16 m** (matching FFVL's 251 m within `0.16 m`). Within 50 m of that point, the ridge climbs to **265.30 m**, which likely explains Syride's 260 m reading (upper takeoff / crest vs lower launch patch). Exact takeoff patch confirmation is **pending** the local pilot meeting (`X1`).

---

## 3. Printable Map Pack Prepared for Pilot Meeting (Agent)

Generated to `build/demo/pilot_map_pack.png` (and mirrored to `%WINDSIM_CACHE%\map-packs\romaniere\pilot_map_pack.png`):
- [x] Hillshade + 10 m contour overview map around Launch 1875 and Landing 1876
- [x] Zoomed 300 × 300 m launch detail with 5 m contours and 25 m / 50 m radius rings
- [x] Slope angle (°) visualization of the Barres Rouges ridge and landing field

---

## 4. Local Pilot Confirmation (Owner — X1)

> Record anonymized confirmation only (no personal identifying information).

| Question | Answer / Status (`confirmed` / `pending`) | Notes |
|---|---|---|
| Actual launch patch location vs FFVL 1875 / Syride 260 m | `pending` | Provisional spawn at FFVL 1875 (`43.7021, 4.9854`) until confirmed |
| Resolution of the 9 m discrepancy (251 m vs 260 m) | `pending` | IGN RGE ALTI 1 m shows 251.16 m at FFVL 1875 and up to 265.30 m within 50 m |
| Official landing field boundaries & hazards (FFVL 1876) | `pending` | |
| Key visual landmarks along the ridge & approach | `pending` | |
| Usual flyable wind direction(s) for ridge soaring (for P0-F4 WindNinja 22.5° grid) | `pending` | Suggested default speed: 6 m/s at 10 m AGL |
| Typical wind speed range at launch | `pending` | |

---

## 5. Owner Sign-Off

- Owner: _TBD_
- Date: _TBD_
- Overall P0-E3 verdict (`pass` / `pending evidence`): **`pending evidence`**
- Provisional spawn decision: _FFVL 1875 (`43.7021, 4.9854`, terrain 251.16 m) until pilot confirms exact launch patch._
