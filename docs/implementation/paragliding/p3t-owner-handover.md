# P3T — Owner handover

What only the owner can do for [P3T](p3t-thermals-and-routes.md). Nothing here has been sent.

## 1. Permission request

For the FFVL CFD team and XContest. One message each. Fill in the brackets.

> Bonjour,
>
> Je développe un simulateur de parapente libre et gratuit (code ouvert, dons facultatifs, aucune vente). Je voudrais que les thermiques d'un site y ressemblent à la réalité.
>
> Je vous demande l'autorisation d'utiliser les traces IGC des vols déclarés autour du site [La Romanière, Barres Rouges, Eyguières], pour les années [années].
>
> - Les traces resteraient sur mon ordinateur. Elles ne seraient ni publiées ni transmises.
> - Le simulateur ne contiendrait que des résultats groupés : l'emplacement et la force habituelle d'un thermique, ou un parcours fréquent, à partir d'au moins 5 vols de 3 pilotes différents.
> - Aucun nom, aucune trace individuelle et aucune date de vol n'y figureraient.
>
> Est-ce possible, et à quelles conditions (mention de la source, licence, accord des pilotes) ? Si oui, sous quelle forme puis-je recevoir ces traces ? Je ne ferai aucun téléchargement automatique sans votre accord.
>
> Merci d'avance,
> [nom]

Record the answer in the [dependency register](../../dependencies.md#5-geospatial--site-data-sources) before using any file.

## 2. Consent of a pilot

Keep the signed or e-mailed answer in `%WINDSIM_PRIVATE%`, never in the repository.

> J'accepte que [nom] utilise mes traces de vol (fichiers IGC) du site [site] pour améliorer un simulateur de parapente libre et gratuit.
>
> - Mes fichiers restent sur son ordinateur et ne sont ni publiés ni transmis.
> - Le simulateur ne peut contenir que des résultats groupés, à partir d'au moins 5 vols de 3 pilotes différents.
> - Je peux demander à tout moment la suppression de mes fichiers. Les résultats seront alors recalculés sans eux.
>
> Nom, date :

## 3. When tracks arrive

1. Put them in `%WINDSIM_PRIVATE%\tracks\romaniere-barres-rouges\`, **one subfolder per pilot**. The 3-pilot rule depends on it.
2. Run:

```powershell
uv run python -m tools.igc.batch --site romaniere-barres-rouges
uv run python -m tools.thermals.build --site romaniere-barres-rouges
uv run python -m tools.routes.propose --site romaniere-barres-rouges
```

3. Read the import and prediction reports in `%WINDSIM_PRIVATE%\reports\romaniere-barres-rouges\`. The prediction report learns from most days and counts how many climbs of the other days it finds, next to what chance would give.
4. Decide whether any number of it may be published. Agents publish none of it without your approval.

About 100 thermal flights over several seasons are needed for a first map (*estimate*).

## 4. Pilot check (P3T-D4)

Fly the [checklist](../../setup/flight-handling.md#checklist-for-thermals-routes-and-effects-owner) in the packaged build, `build\packages\Windows\FreeFlightLab.exe`. The same flights serve P3-D1.
