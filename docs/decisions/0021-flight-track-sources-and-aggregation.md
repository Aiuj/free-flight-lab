# ADR-0021: Flight track sources, aggregation and what may ship

| Field | Value |
|---|---|
| Status | Proposed. Each source needs the owner's decision (P3T-A1) |
| Stage | P3T |
| Scope | `tools/igc/batch.py`, `tools/thermals/`, `tools/routes/`, site packages |
| Review date | When the first permission or refusal arrives |

## Context

Thermals and routes of a site come best from many recorded flights. A track is personal data, and the terms of the platforms differ ([sources checked](../implementation/paragliding/p3t-thermals-and-routes.md#where-the-tracks-can-come-from)).

## Decision

1. **Sources.** Own tracks and tracks given with written consent come first. A platform is used only with its written permission. No scraping and no automated bulk download.
2. **Storage.** Tracks, consent records and every report made from them stay in `%WINDSIM_PRIVATE%`. The reports number the pilots, but they name the files, so they are private too.
3. **Threshold.** A thermal or a route counts as *observed* with at least 5 flights by 3 different pilots. The tools apply it. Below it, a place is a single observation and is not written to the site file.
4. **Shipping.** An observed entry may be committed or shipped only when the source of every flight behind it allows it, and after the owner approves that output.
5. **thermal.kk7.ch.** Its data is never committed or shipped (CC BY-NC-SA 4.0, [ADR-0019](0019-open-source-with-donations.md)).

## Consequences

- Nothing observed exists today: no source is approved and no track is available. All thermals and routes of La Romanière are terrain *estimates*.
- A site with few pilots may never pass the threshold. It keeps its terrain estimates.
