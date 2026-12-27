# ADR-0002: Recording Format v0 and State Hash

| Field | Value |
|---|---|
| Status | Accepted (P0) |
| Date | 2026-12-19 |
| Task | P0-B6 |
| References | [p0-prove-the-inputs.md §5.3](../implementation/paragliding/p0-prove-the-inputs.md#53-recording-and-state-hash-b6), [conventions.md](../conventions.md) |

---

## Context

`libwindsim` must record deterministic simulation sessions and replay them bit-identically on the same build and platform across headless runs and simulated render rates (72 Hz, 90 Hz, stalled frames). Recordings must also reject incompatible sessions (wrong sport, incompatible module major version or schema version, mismatched site or equipment hash) with a clear error message naming the field, expected value, and found value.

In P0, debuggability, human inspection, and zero-dependency parsing in both C++ and Python matter more than compact binary storage.

## Decision

1. **Recording format v0: JSON Lines (`.jsonl`)**, UTF-8, invariant culture:
   - **Line 1 (`type: "header"`)**: `format_version` (`0`), `build_id` (commit, compiler, flags hash, platform), `sport_id`, `module_version`, `schema_versions` (equipment, command, snapshot), `tick_rate_hz`, `integrator`, `seeds`, `site_id`, `site_manifest_sha256`, `equipment_id`, `equipment_sha256`, `wind_case_id`, `wind_case_sha256`, `atmosphere`, and `initial_state`.
   - **Command lines (`type: "cmd"`)**: Emitted only on ticks where quantized commands change, carrying `tick` (`uint64`) and quantized integer command fields (e.g. 1/10,000 units for paragliding v0).
   - **Checkpoint lines (`type: "checkpoint"`)**: Emitted every **1,000 ticks** and at the **final tick** (or touchdown), carrying `tick` and `state_hash` (16-char lowercase hex of the 64-bit unsigned hash).
2. **State hash: 64-bit FNV-1a** (offset basis `0xcbf29ce484222325`, prime `0x100000001b3`), implemented in-house with zero external dependencies, computed over a **canonical little-endian byte stream** of:
   - current `tick` (`uint64_t`),
   - sport mutable state (normalized `-0.0` → `+0.0` before hashing IEEE-754 `double`s),
   - RNG stream counters.
3. **Strict mismatch policy**:
   - **Hard reject** (with field name, expected, and found values): unknown `format_version`, mismatched `sport_id`, mismatched `module_version` major number, mismatched command/equipment/snapshot schema version without an explicit migration, mismatched `site_manifest_sha256`, `equipment_sha256`, or `wind_case_sha256`.
   - **Warning (informative hash comparison)**: `build_id` or platform mismatch (per `general-design.md §1.2`, bit-exact hashes are guaranteed only on the same build and platform).

## Consequences

- **Positive**:
  - Recordings are trivially diffable, greppable, and inspectable in any text editor or Python script.
  - Zero third-party binary serialization dependencies in P0.
  - Quantized commands eliminate float-formatting round-trip drift in recorded inputs.
- **Negative / Deferred**:
  - JSONL is larger than a binary stream for long VR sessions with frequent controller updates.
  - **Revisit in P1**: Evaluate a compact binary framing (`format_version: 1`) once live gamepad/VR controller input rates are measured.
