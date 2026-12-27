# P0-E3 Site Endpoints & Launch Discrepancy Report (Template)

> **Executor: `A→O` (Agent samples terrain & prepares printable map pack; Owner confirms with the local pilot and records answers).**
> Copy this template to `docs/reports/p0/site-endpoints.md` when executing P0-E3 against the IGN RGE ALTI 1 m terrain (or note clearly if reporting against the synthetic P0 fixture).
> Per [AGENTS.md §7](../../../AGENTS.md#7-data-privacy-and-the-network), **never** include pilot names, contact details, or raw private IGC tracks in this committed report.

| Field | Value |
|---|---|
| Site | La Romanière – Barres Rouges (Eyguières, Bouches-du-Rhône, France) |
| Report status | `pending evidence` (update after E2 real terrain + X1 pilot meeting) |
| Date | _YYYY-MM-DD_ |
| Terrain source | _IGN RGE ALTI 1 m (edition/date) OR `tests/fixtures/sites/romaniere-synthetic` (specify clearly)_ |
| Site frame | Local Transverse Mercator centred on site origin, `z` = NGF-IGN69 (`EPSG:5720`), see [ADR-0003](../../decisions/0003-site-frame-and-vertical-datum.md) |
| Reproduction command | `uv run python -m tools.site_pipeline.terrain ...` _(record exact command)_ |

---

## 1. Reference Coordinates & Excluded Records

Checked against [general-design.md §5.1](../../design/general-design.md#site-priorities) (2026-12-18):

- **Included FFVL records**:
  - Launch: **FFVL 1875** (`43.7021, 4.9854`, reported elevation **251 m**, updated 2026-11-30)
  - Landing: **FFVL 1876** (`43.6958, 4.9867`, reported elevation **109 m**, updated 2026-11-30)
- **Secondary elevation reading**:
  - **Syride Barres Rouges**: reported launch elevation **260 m** (+9 m above FFVL 1875)
- **Explicitly excluded records**:
  - Historic Romanière FFVL record **432** — excluded.
  - Planfait landing FFVL record **1159** — excluded (belongs to Planfait).

---

## 2. Terrain Model Sampling Results (Agent)

| Point | Source | WGS84 Lat (°) | WGS84 Lon (°) | Site Frame `x` East (m) | Site Frame `y` North (m) | Published Elevation (m) | Sampled Terrain `z` (m) | Delta `z - published` (m) | Local Slope / Notes |
|---|---|---|---|---|---|---|---|---|---|
| Launch (FFVL 1875) | FFVL 1875 | 43.7021 | 4.9854 | _TBD_ | _TBD_ | 251.0 | _TBD_ | _TBD_ | |
| Launch (Syride ref) | Syride page | 43.7021 | 4.9854 | _TBD_ | _TBD_ | 260.0 | _TBD_ | _TBD_ | 9 m discrepancy vs FFVL |
| Landing (FFVL 1876) | FFVL 1876 | 43.6958 | 4.9867 | _TBD_ | _TBD_ | 109.0 | _TBD_ | _TBD_ | |

### Elevation Range Around Launch 1875
- Radius `25 m`: min _TBD_ m, max _TBD_ m
- Radius `50 m`: min _TBD_ m, max _TBD_ m
- Radius `100 m`: min _TBD_ m, max _TBD_ m
- **Horizontal round-trip accuracy check (E2)**: max error _TBD_ m (threshold: `< 0.1 m`)

---

## 3. Printable Map Pack Prepared for Pilot Meeting (Agent)

Stored locally in `%WINDSIM_CACHE%\map-packs\romaniere\` (not committed if derived from unapproved datasets):
- [ ] Hillshade + 10 m contour map around Launch 1875 and Landing 1876
- [ ] Candidate launch patch overlay with coordinate grid
- [ ] Slope / aspect visualization of the Barres Rouges ridge

---

## 4. Local Pilot Confirmation (Owner — X1)

> Record anonymized confirmation only (no personal identifying information).

| Question | Answer / Status (`confirmed` / `pending`) | Notes |
|---|---|---|
| Actual launch patch location vs FFVL 1875 / Syride 260 m | `pending` | _Provisional spawn at FFVL 1875 until confirmed_ |
| Resolution of the 9 m discrepancy (251 m vs 260 m) | `pending` | |
| Official landing field boundaries & hazards (FFVL 1876) | `pending` | |
| Key visual landmarks along the ridge & approach | `pending` | |
| Usual flyable wind direction(s) for ridge soaring (for P0-F4 WindNinja 22.5° grid) | `pending` | _Suggested default speed: 6 m/s at 10 m AGL_ |
| Typical wind speed range at launch | `pending` | |

---

## 5. Owner Sign-Off

- Owner: _TBD_
- Date: _TBD_
- Overall P0-E3 verdict (`pass` / `pending evidence`): **`pending evidence`**
- Provisional spawn decision: _FFVL 1875 (43.7021, 4.9854) until pilot confirms exact launch patch._
