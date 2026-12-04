# Fonti dei dati del terreno

I dati restano fuori dal repository, in `/media/randolph/Data/Melchior-dati/terreno`. Nel gioco finiscono solo rilievi e copertura **ricomposti e deformati**: nessun toponimo, confine, strada o infrastruttura reale. Zarevlia resta un luogo di fantasia.

## Dati scaricati (2026-11-26, con l'approvazione dell'utente)

| File | Fonte | Licenza |
|---|---|---|
| `dem/Copernicus_DSM_COG_10_{N43_00_E024_00, N44_00_E028_00, N49_00_E072_00}_DEM.tif` | Copernicus DEM GLO-30, archivio pubblico su AWS (`copernicus-dem-30m`) | Copernicus DEM GLO-30 Public: uso libero, anche commerciale, con attribuzione |
| `copertura/ESA_WorldCover_10m_2021_v200_{N42E024, N42E027, N48E072}_Map.tif` | ESA WorldCover 10 m 2021 v200 (`esa-worldcover` su AWS) | CC BY 4.0 |

## Zone d'origine

Scelte perché il paesaggio è simile a quello d'ispirazione e perché **non sono legate al conflitto**:

| Zona | Centro (lat, lon) | Ruolo nella mappa |
|---|---|---|
| A — altopiano di loess danubiano | 43,42; 24,62 | base: campi, valli incise, forre |
| B — piana del Danubio e altopiano | 44,25; 28,20 | il fiume del fronte, con piana alluvionale e paludi |
| C — steppa mineraria | 49,70; 72,65 | distretto minerario con cumuli di scorie |

## Attribuzioni da riportare nei titoli di coda

- Produced using Copernicus WorldDEM-30 © DLR e.V. 2010-2014 and © Airbus Defence and Space GmbH 2014-2018 provided under COPERNICUS by the European Union and ESA; all rights reserved.
- © ESA WorldCover project 2021 / Contains modified Copernicus Sentinel data (2021) processed by ESA WorldCover consortium (CC BY 4.0).
