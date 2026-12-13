# CloudFX (RNODE)

Effet VST3 / AU / Standalone : le **Clouds** de Mutable Instruments (texture synthesizer, Émilie
Gillet), avec son code DSP d'origine (`eurorack/clouds`, MIT), dans l'interface RNODE (même kit
`RnodeUi` que KickSynth / TomSynth / EVRY-1). Panneau **CLD-1**.

## Chaîne

```
IN ─┬─ IN GAIN ─ SRC hôte → 32 kHz ─ trames 16 bits ─ Clouds (blocs de 32) ─ SRC 32 kHz → hôte ─┐
    │                                                                                         ├─ DRY/WET ─ OUTPUT ─ OUT
    └──────────────── dry pleine bande, retardé de la latence (2,5 ms) ───────────────────────┘
```

Clouds tourne **comme sur le module** : 32 kHz (fréquence de son codec), blocs de 32 trames,
entrées / sorties 16 bits, mémoires de 118 784 et 65 408 octets (longueurs de buffer, nombre de
grains, réverbération et filtres identiques au matériel), `Prepare()` entre deux blocs (sa boucle
principale). Les potards sont lissés une fois par bloc avec les coefficients du `CvScaler` du
module (position 0,05, density / size / pitch / texture 0,01, blend 0,05).

Ce qui diffère du module, volontairement :

- **Dry / wet** fait au taux de l'hôte : le signal sec reste en pleine bande (le module le
  ferait passer par son codec 32 kHz), retardé exactement de la latence du chemin 32 kHz. Même
  loi sin / cos que le module, normalisée pour que 0 % = le sec à l'unité et 100 % = la sortie
  du module à fond wet.
- Les quatre paramètres que le potard **BLEND** fait défiler (dry/wet, spread, feedback,
  reverb) ont chacun leur bouton.
- **PITCH** est continu sur ±48 demi-tons (plage potard + V/OCT), sans la quantification du
  potard.
- **OUTPUT** n'existe pas sur le module.

Conversion de fréquence : sinc fenêtré (Kaiser), 2 × 24 coefficients, 512 phases, coupure à
0,91 × la plus basse des deux fréquences de Nyquist (14,5 kHz vers 32 kHz, comme le filtre
anti-repliement d'un codec). Latence constante quelle que soit la phase des blocs : 110 / 120 /
240 / 480 échantillons à 44,1 / 48 / 96 / 192 kHz (2,5 ms), reportée à l'hôte ; le bypass est
retardé d'autant.

## Ampli de ligne

Le signal traité (pas le dry) traverse un ampli de ligne à transistor modélisé comme un circuit
(`src/dsp/LineAmp.h`, le même que KickSynth ; valeurs de composants supposées), puis son condensateur de
sortie (5 Hz). Il est toujours actif, sans réglage : le module d'origine n'a pas cet étage. Mesuré sur les
programmes d'usine : niveau ±0,02 dB, CPU +3,8 % (cycles).

## Commandes

- **MODE** (bouton du module) : GRANULAR, STRETCH (pitch shifter / time stretcher WSOLA),
  LOOPING DELAY, SPECTRAL (phase vocoder). Les rôles des cinq potards changent avec le mode :
  infobulles et titre de section suivent.
- **QUALITY** (en-tête) : 16 bits stéréo (1,02 s de buffer), 16 bits mono (1,86 s), 8 bits
  stéréo (µ-law à 16 kHz, 4,09 s), 8 bits mono (7,42 s). Changer de qualité vide le buffer,
  comme sur le module.
- **POTS** : POSITION, SIZE, PITCH, DENSITY (granulaire : midi = aucun grain, à gauche grains
  réguliers, à droite grains aléatoires), TEXTURE.
- **BLEND** : DRY/WET, SPREAD (pan aléatoire par grain, mode granulaire seulement), FEEDBACK
  (filtré passe-haut, limité ; avec FREEZE il alimente la réverbération), REVERB.
- **BUFFER** : le buffer d'enregistrement sur toute sa longueur (le plus récent à droite), avec
  en cyan la zone lue par le mode courant (grains, fenêtre WSOLA, prise du delay ou boucle
  gelée), calculée avec les formules du code du module. Glisser = POSITION.
- **FREEZE** : arrête l'enregistrement. Contrôle de jeu : automatisable, mais ni enregistré ni
  rappelé par les presets.
- **TRIGGER** : l'entrée trigger du module. Le pad ou **une note MIDI** déclenche un grain
  (granulaire, DENSITY à midi), relance la fenêtre (stretch), cale le delay sur l'intervalle
  entre deux triggers (looping delay) ; maintenu = gate (glitch du mode spectral). En AU c'est
  un *music effect* (aumf) pour recevoir le MIDI.
- **LEVELS** : IN GAIN ±18 dB (niveau dans le codec 16 bits, LED CLIP au plafond, le sec n'est
  pas touché), OUTPUT −24…+12 dB, crêtemètres IN / OUT.
- **Presets** : 19 programmes d'usine (Init + chaque mode et qualité), presets utilisateur en
  `.cldpreset` dans `~/Library/Audio/Presets/RNODE/CloudFX`, Program Change + Bank Select.

## Correctifs du code Clouds (`src/mi_patches`)

Deux fichiers sont des copies corrigées, trouvées avant le submodule (qui reste intact) :

| fichier | correctif |
|---|---|
| `clouds/dsp/window.h` | `Window::Start()` remet `done_` à faux. Sans cela une fenêtre WSOLA démarrée reste « terminée » et le mode STRETCH se tait après quelques ms (reproduit avec le processeur seul, à 32 kHz) |
| `clouds/dsp/correlator.cc` | pas de décalage de 32 bits quand le candidat est aligné sur un mot : indéfini en C++, 0 sur le Cortex-M4 du module, le mot non décalé sur x86 / arm64 |

## Mesures (`build/cld_test`)

| mesure | résultat |
|---|---|
| latence, 29 phases de bloc | 110 / 120 / 221 / 240 / 480 échantillons à 44,1 / 48 / 88,2 / 96 / 192 kHz, ±1 |
| null test du sec (DRY/WET 0) | erreur 0 (entrée retardée de la latence, au bit près) |
| niveau wet, looping delay en simple retard, sinus −12 dBFS | −7,36 / −7,48 / −8,9 dB à 100 Hz / 1 kHz / 10 kHz, identique à 44,1 / 48 / 96 kHz (Clouds seul à 32 kHz : −7,48 / −8,4 dB) |
| 4 modes × 4 qualités | sortie vivante, finie, sans sous-alimentation du convertisseur |
| FREEZE, entrée coupée | −240 dB ouvert, −28 dB gelé |
| TRIGGER, DENSITY à midi | −174 dB sans trigger, −36 dB après |
| CPU (48 kHz, Apple Silicon) | 0,8 à 1,4 % d'un cœur selon le mode |

## Compilation

JUCE et eurorack viennent de `../evoPlugin/libs` (à changer avec `-DCLD_LIBS=...`) :

```
cmake -S . -B build -G "Unix Makefiles" -DCMAKE_BUILD_TYPE=Release
cmake --build build -j8
```

Le VST3 et l'AU sont copiés dans `~/Library/Audio/Plug-Ins` (AU validé par
`auval -v aumf Cld1 Rnod`).

## Outils

| outil | vérifie |
|---|---|
| `build/cld_test` | latence, null test, niveaux, modes × qualités, freeze, trigger, NaN, CPU |
| `build/cld_render <dossier> [entrée.wav]` | rendu WAV 32 bits de chaque programme (phrase de test intégrée sans entrée), latence compensée |
| `build/cld_selftest_artefacts/Release/cld_selftest` | processeur : paramètres, programmes, FREEZE hors presets, état, note MIDI = trigger, bypass retardé, mono, éditeur |
| `build/cld_hosttest_artefacts/Release/cld_hosttest` | chargement du VST3 comme un hôte : paramètres, programmes, latence, audio, état, éditeur |
| `build/cld_snapshot_artefacts/Release/cld_snapshot out.png [programme]` | capture PNG du panneau après passage d'un signal |

## Sources

- Code source de Clouds : https://github.com/pichenettes/eurorack (dossier `clouds`, MIT).
- Manuel de Clouds (Mutable Instruments) pour le rôle des commandes par mode.
