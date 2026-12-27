# ADR-0029: The game in French and in English

| Field | Value |
|---|---|
| Status | Implementation awaiting review |
| Stage | P4 (P4-A17) |
| Scope | `WindSimLanguage` and every text of the Unreal host |
| Review date | P4 exit, after the owner's check |

## Context

The menus were in French only, and some instructions in flight in English only. The owner asked for a choice between French and English in the main menu.

## Decision

1. The main menu has a row *Langue / Language*, with the same label in both languages. It changes every text at once, on the screen, on the vario and in the headset, without a restart or a new flight.
2. The choice is saved in `settings.json` as `language`, `fr` or `en`. The first start follows the language of Windows: French when it is French, English otherwise. Settings written before this choice stay in French. The default values (R) keep the language.
3. Both versions stand side by side in the code: `WsTr` for a plain text, `WS_PRINTF` for a format. The compiler checks both formats against the same values. The localization tools of Unreal were not chosen: they need a gather and compile step in the editor and binary files, which is much for two languages and short texts. A third language would be the time to move to them.
4. Names in the data files stay in French. `WsName` translates the common ones (routes, beacons, the generic wing). Place names are never translated.
5. A translated text is only drawn. It is never saved as a key or tested by the game logic. `DescribeDay`, which finds route results again, always answers in French, so older results still compare.
6. A replay does not change the language, since its settings may come from someone else.
7. The French texts keep the rule of no accents.

International abbreviations of the instruments, such as VARIO, ALT MSL and TAS, are the same in both languages.

## Consequences

- A new text needs both languages. `WindSim.P4.LanguageComplete` finds a menu row, a control or a route without its English version. It does not read the messages in flight.
- The language of the log follows the language of the game in a few lines.

## Reproduce

```powershell
./scripts/unreal.ps1 build
./scripts/unreal.ps1 test    # WindSim.P4.LanguageChoice, LanguageComplete, LanguageChangesNothingElse
```

Review shots: `-WindSimLang=en` or `fr`, with the options of [ADR-0028](0028-map-first-menus-and-latched-ears.md#reproduce).
