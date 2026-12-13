# Sinthi (RNODE)

Émulation du **Synthi AKS** par **modélisation de circuits** : trois oscillateurs, bruit, filtre / oscillateur à échelle de diodes, générateur d'enveloppe trapézoïdal, modulateur en anneau, amplificateurs d'entrée, deux canaux de sortie, et la **matrice de fiches** comme vrai réseau résistif. Plug-in JUCE (VST3 / AU / autonome) dans le style RNODE, avec des extensions au-delà de l'AKS : modules du Synthi 100, matrice étendue 37 × 43 à fiches potard, peigne, replieur, saturation (docs/05). La banque d'usine compte 64 objets expérimentaux, frappés, frottés ou secoués, dont toutes les modulations sont dans la matrice.

## État

| Étape | État |
|---|---|
| 1. Recherche, choix de révision | cartes Synthi A / AKS (`docs/01-recherche.md`) |
| 2. Analyse des circuits | transcriptions ngspice `spice/circuits/`, vérifications (`docs/02-analyse-circuits.md`) |
| 3. Modèles temps réel | réductions ajustées sur ngspice, tables générées dans `src/dsp/tables/` ; erreurs et registre des hypothèses dans `docs/03-modeles-temps-reel.md` |
| 4. Matrice, MIDI, banque | `docs/04-matrice-et-midi.md` ; banque générée et calibrée sur le moteur (`tools/make_presets.py --render`) |
| 5. Plug-in | processeur, presets usine + utilisateur, interface PANEL / MATRIX et EXPRESSION / MIDI, clavier RNODE ; contrôle VST3 de type DAW réussi |
| 6. Profils | Factory / Vintage / Experimental : tirages de composants à partir d'une graine, sensibilités ngspice, alignement du manuel ; validés contre des tirages complets dans ngspice (`docs/03`, « Profils ») |
| À faire | outil d'alignement interactif |

Hors périmètre, par décision : réverbération à ressort, clavier KS, joystick. Les lignes 14–16 de la matrice portent KEY, la molette et l'aftertouch.

## Construire

```sh
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --target SinthiPlugin_All -j10     # VST3, AU, Standalone
cmake --build build --target ems_smoke ems_vst3_check ems_render
```

JUCE est pris dans `../evoPlugin/libs/JUCE`, comme pour les autres plug-ins de la suite.

Installation (pas de copie automatique, comme le reste de la suite), puis nouveau scan dans le DAW :

```sh
ditto build/SinthiPlugin_artefacts/Release/VST3/Sinthi.vst3 ~/Library/Audio/Plug-Ins/VST3/Sinthi.vst3
ditto build/SinthiPlugin_artefacts/Release/AU/Sinthi.component ~/Library/Audio/Plug-Ins/Components/Sinthi.component
auval -v aumu Snth Rnod
```

## Outils

| Commande | Rôle |
|---|---|
| `ems_render <preset\|0> out.wav [s] [note] [t...] [id=v...]` | rendu hors ligne du moteur (même interface qu'evo_render ; `SR`, `VEL`, `HOLD`, `BLOCK`, `CPU=1`) |
| `ems_smoke [snapshot.png [page]]` | processeur et éditeur sans hôte : 64 presets, clavier, état, capture de l'interface |
| `ems_vst3_check <Sinthi.vst3>` | chargement par l'hôte VST3 de JUCE : fréquences 44,1 / 48 / 96 kHz, blocs de 1 à 2048, état, automation aléatoire, éditeur |
| `ems_filter_check`, `ems_env_sim` + `tools/env_check.py` | validation du filtre et de l'enveloppe contre ngspice |
| `ems_env_law` | lois de temps des cadrans de l'enveloppe → `spice/data/env_law.json` |
| `spice/extract_sens.py` | sensibilités des composants (oscillateurs, filtre) → `src/dsp/tables/SensTables.h` |
| `ems_profile_dump <profil> <graine>`, `tools/profile_check.py` | tirages d'un instrument ; vérification contre ngspice avec tous les composants tirés |
| `tools/make_presets.py --render <ems_render>` | génère la banque, accorde les patchs, trouve le seuil d'oscillation de chaque ping, règle les volumes sur 8 frappes |

## Processeur

Mono, 48 kHz : environ 4 % d'un cœur en Eco (×1), 9 % en Normal (×2), 17 % en High (×4). Les modules sans fiche sur leurs lignes de sortie ne sont pas calculés. À la préparation, le circuit est mis sous tension pendant une seconde silencieuse, pour que les condensateurs de liaison soient chargés avant la première note.
