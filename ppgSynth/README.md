# PpgSynth (RNODE WAVE)

Modélisation du **PPG Wave 2.2 / 2.3** en VST3 / AU / Standalone : oscillateurs à tables d'ondes
8 bits, filtre analogique SSM 2044, enveloppes logicielles. Interface RNODE et fonctions
d'evoPlugin / granuSynth : MPE, accordages, matrice de modulation, presets, suréchantillonnage.

## Tables d'ondes

- 64 ondes de 128 points par table. Les positions 0–59 sont balayées par les modulations. Les
  positions 60–63 sont les « upper waves » (triangle, impulsion, carré, dent de scie), les mêmes
  dans toutes les tables. Un départ sur 60–63 y reste, les modulations ne l'en font pas sortir.
- Comme sur le PPG, une table est faite de quelques ondes clés, et les positions entre elles sont
  calculées par interpolation des échantillons.
- 30 tables générées : résonances, PWM, sync, additives, orgue, voyelles, cloches, wavefolder,
  distorsion de phase, bit-crush, bruit numérique, harmonique seule, accords, etc. Aucune donnée
  ROM. La table **User** s'importe depuis un fichier audio (IMPORT .WAV) :
  - le fichier est découpé en cycles de 2048 / 1024 / 512 / 256 / 128 échantillons (tables façon
    Serum) ;
  - chaque cycle est ramené à 128 points ;
  - avec moins de 60 cycles, ils deviennent des ondes clés, interpolées entre elles ;
  - la table importée est gardée dans les presets et dans l'état du projet.
- **DAC PPG 8-bit** : chaque onde est lue en 128 pas par cycle à travers un convertisseur 8 bits,
  donc en escalier. Le moteur joue le spectre exact de cet escalier :
  `c_k = X[k mod 128] / 128 · sinc(k / 128)`. On obtient :
  - les harmoniques de l'onde, avec la légère perte d'aigus du maintien (sinc) ;
  - les images autour de 128 × f0, qui font le grain du PPG dans le grave (mesurées à −46 dB) ;
  - aucun repliement : les tables sont filtrées par octave (mip-maps de 2048 points).

  Le mode **Clean** joue les mêmes ondes sans arrondi 8 bits ni images.
- **SCAN Stepped** (comme le PPG) : la position change par pas entiers, à la fin d'un cycle.
  **Smooth** : fondu entre les ondes voisines.
- Écran : les 64 ondes empilées en perspective, façon Waveterm. L'onde jouée par A est en rose,
  celle de B en cyan, et un zoom montre les 128 pas. Clic ou glisser sur la pile : WAVE A
  (Maj ou Alt : WAVE B).

## Voix (architecture du Wave 2.2 / 2.3)

| bloc | rôle |
|---|---|
| OSC A / B | onde de départ propre à chacun, niveaux, octave ; B avec demi-tons et détune. KEY>WAVES : position suivant le clavier (100 % = 8 positions par octave) |
| ENV 1 | ADSR vers le VCF et vers les ondes (100 % = 60 positions) |
| ENV 2 | ADSR du VCA |
| ENV 3 | attaque / déclin + quantité, vers Pitch A+B, Pitch B, Waves A+B ou Waves B |
| ENV CLOCK | **PPG Steps** : enveloppes calculées par tics de 2 ms, niveaux 8 bits (comme le logiciel du PPG) ; Smooth |
| LFO | triangle, scie ↓ / ↑, carré, S&H, sinus ; délai d'entrée ; Free, Key ou Tempo (divisions du DAW) ; vers ondes, hauteur, VCF, VCA ; la molette dose la profondeur (WHEEL) |
| VCF | SSM 2044 24 dB : cascade de transconductances saturées ; le grave s'amincit quand l'emphasis monte, auto-oscillation en haut de course ; key track, vélocité, drive (saturation ADAA) |
| VCA | vélocité, niveau, répartition des voix dans le stéreo (SPREAD) |
| ARPEGGIATOR | le 2.2 en avait un : Up, Down, Up/Down, Random, Order, 1 à 4 octaves, gate, Hold, calé sur le tempo et la position du DAW (tourne au tempo de l'hôte quand le transport est arrêté) |

Les oscillateurs sont numériques (horloge à quartz) : la dérive (DRIFT) porte surtout sur le
filtre, la hauteur ne bouge que d'un cheveu. Chaque carte voix a ses tolérances (coupure,
niveau). Le bruit et la quantification des CV (CV NOISE) viennent d'evoPlugin.

## Matrice de modulation et MPE

Les lignes sont les sources : LFO 1, LFO 2, ENV 1, ENV 3, MOD WHEEL, VELOCITY, KEY, BEND (X),
PRESSURE (Z), TIMBRE (Y, CC74), RANDOM. Les colonnes sont les destinations : WAVE A, WAVE B,
PITCH, PITCH B, A/B MIX, CUTOFF, EMPH, LEVEL, PAN, LFO RATE, LFO AMT. Le maniement est celui de
granuSynth : glisser une cellule (Maj : réglage fin), double-clic pour la remettre à 0, clic
droit pour choisir une valeur.

Son d'init : TIMBRE fait balayer les deux oscillateurs (+40 %), PRESSURE ouvre le filtre (+25 %).
Modes de jeu : Poly, MPE (canal 1 = maître, plage MPE réglable) et Mono (glide, legato), jusqu'à
16 voix. L'arpégiateur est désactivé en MPE.

## Mémoire de l'étage analogique

Le mélangeur est couplé au filtre par un condensateur (1 µF dans 47 kΩ, valeurs supposées) : un son
fort ou saturé y laisse une charge qui décale le point de travail du filtre, puis revient en 47 ms.
L'ancienne EQ de sortie d'evoPlugin (+0,6 dB vers 90 Hz, −1 dB au-dessus de 14 kHz) est retirée :
aucun circuit ne la justifiait. Mesuré sur les 19 programmes à Analog 100, par rapport à avant :
niveau −0,46 à +0,01 dB, CPU +0,4 % ; Analog 0 identique au bit près (`ppg_warmbench cpu|hash|level`).
L'*Analog Character* est toujours à 100, sans potard ni automation ; « Analog 0 » n'existe que dans le moteur, pour les mesures.

## Effets, accordage, presets

- Chorus Juno (I, II, I+II, repris d'evoPlugin), delay ping-pong, reverb FDN, étage de sortie.
- Accordages comme sur evoPlugin : gammes historiques, EDO, Scala (.scl / .kbm), MTS-ESP, SysEx
  MIDI Tuning.
- 19 programmes d'usine, puis les presets utilisateur (`.ppgpreset`, avec la table importée et la
  gamme Scala) dans `~/Library/Audio/Presets/RNODE/PpgSynth`. Boutons SAVE AS / REPLACE / DEL ;
  Program Change et Bank Select sont pris en charge.

## Compilation

JUCE, madronalib et le client MTS-ESP viennent de `../evoPlugin/libs` (ou `-DPPG_LIBS=...`). Les
Command Line Tools suffisent :

```
cmake -S . -B build -G "Unix Makefiles" -DCMAKE_BUILD_TYPE=Release
cmake --build build -j8
```

Le VST3 et l'AU sont copiés dans `~/Library/Audio/Plug-Ins`.

## Tests

| outil | vérifie |
|---|---|
| `build/ppg_test_artefacts/Release/ppg_test` | tables (interpolation, 8 bits, upper waves), hauteur jouée, images du DAC PPG et absence en Clean, absence de repliement, balayage pas à pas / lissé, matrice, KEY>WAVES, ENV 3, enveloppes 8 bits, MPE (bend et timbre par note), 19-EDO, arpégiateur (nombre de pas au tempo, ordre, Hold), programmes d'usine, passage des tables au thread audio, import .wav, presets, état DAW, Program Change, CPU |
| `build/ppg_render_artefacts/Release/ppg_render <dossier> [s]` | rendu WAV des programmes d'usine avec expression MPE, niveaux, CPU |
| `build/ppg_hosttest_artefacts/Release/ppg_hosttest` | chargement du VST3 comme un hôte : paramètres, son, état, éditeur |
| `build/ppg_snapshot_artefacts/Release/ppg_snapshot out.png` | captures PNG (pad, MPE, accordage) |
| `auval -v aumu Ppg1 Rnod` | validation de l'AU |
