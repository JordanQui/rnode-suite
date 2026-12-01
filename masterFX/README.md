# MasterFX (RNODE)

Effet VST3 / AU / Standalone pour le **master d'Ableton** : une tranche de bus façon console
SSL 4000 G (préampli de ligne, EQ E/G, compresseur de bus 82E26 / 82E27 avec VCA dbx 202) dont
le compresseur fonctionne aussi en **limiteur** avec émulation du **drive des transistors**,
suivie d'un étage **HARMONICS** modelé sur la section saturation de l'**Overstayer Modular
Channel 8755**. Mêmes bibliothèques et même look RNODE que evoPlugin / metaSynth / granuSynth.

## Chaîne

```
IN ─ récepteur NE5534 (TRIM) ─ HPF 18 dB/oct ─ EQ 4 bandes E/G ─ étage classe A (DRIVE)
   ─ VCA dbx 202 ◄─ sidechain 82E26/82E27 (stéréo liée) ─ MIX parallèle ─ ampli de ligne 5532
   ─ HARMONICS 8755 (CURVE, DRIVE, MAS 2/3, SAT, HEX, SAT/DRY FEED)
   ─ OUTPUT ─ étage de sortie à transistors qui sature au CEILING (CLIP) ─ OUT
```

Le moteur analogique tourne en volts (0 dBFS crête = +20 dBu), suréchantillonné 1x / 2x / 4x
par des demi-bandes FIR à phase linéaire (latence entière reportée à l'hôte : 0 / 55 / 61
échantillons, le bypass est retardé d'autant).

## Modèles de composants (`src/dsp/Circuits.h`)

Chaque élément non linéaire est résolu depuis son équation de composant, pas par une courbe
de transfert ajustée à l'oreille :

| étage | modèle |
|---|---|
| Récepteur de ligne | NE5534 : couplage 22 µ / 22 K (0,33 Hz), slew 13 V/µs, saturation douce des rails (±16,5 V) |
| DRIVE (entrée) | étage émetteur commun classe A, **Ebers-Moll** avec dégénérescence (1 mA, Re 220 Ω, Rc 4k7, 18 V). Résolu exactement (Newton sur le courant alternatif, log1p). Côté blocage : queue exponentielle douce ; côté saturation : coude Vce,sat plus dur → écrêtage asymétrique, H2 dominant, condensateur de liaison qui retire le décalage continu. Niveau compensé : DRIVE change la couleur, pas le volume |
| VCA | cellule **Blackmer** (dbx 202 / THAT 2181) : partage classe AB translinéaire iN·iP = Ib², résistance d'émetteur ohmique dans chaque moitié → unité exacte à 0 dB, distorsion impaire qui croît avec le niveau **et** avec la variation de gain (réduction comme make-up), résidu de symétrie NPN/PNP (H2 + fuite de commande) |
| Sidechain | VCA de sidechain qui suit les VCA audio (la boucle se ferme à travers lui : compresseur à contre-réaction construit sur l'entrée), redresseur double alternance (déséquilibre de 2,8 % entre alternances), réseau de ratio, diode **1N4148 Shockley** (Is 2,52 nA, n 1,84), résistance d'attaque, nœud de temporisation. G et D se rejoignent au nœud par leurs diodes (OU à diodes) |
| Temporisation | valeurs du schéma publié (clone Gyraf des cartes 82E26/82E27) : attaque 820R / 2K7 / 8K2 / 27K / 82K / 270K, release 180K / 270K / 560K / 1M2 ∥ 470 n, **AUTO** = (750K ∥ 470 n) en série avec (91K ∥ 6µ8), tampon 3M3, filtre de CV 100R / 100 n, VU-mètre 100 µA/dB via 4K7 (0,47 V par dB au nœud). Intégration implicite (Euler arrière + Newton encadré) ; courant diode + résistance en forme fermée (fonction oméga de Wright) |
| Limiteur | position **LIMIT** du ratio : gain de boucle 60 avec un coude de 1 dB (~40:1 effectif). Avec l'attaque 0,1 ms la constante effective est R·C / (1 + gain de boucle) : le limiteur à contre-réaction saisit les crêtes, l'étage de sortie à transistors (CLIP) arrondit ce qui dépasse jusqu'au CEILING. Plafond garanti en sortie |
| EQ | filtres SVF de **madronalib** (formes Cytomic) : HF / LF en plateau ou cloche, HMF / LMF en cloche. Type E : Q constant ; type G : Q proportionnel au gain, plateaux avec léger dépassement. HPF 18 dB/oct (1er + 2e ordre Q 1) |
| HARMONICS 8755 | voir ci-dessous |
| Sortie | push-pull à transistors : linéaire jusqu'à 90 % du CEILING puis saturation douce, jamais au-delà |

### HARMONICS (Overstayer Modular Channel 8755)

Overstayer ne publie pas de schéma. Ce qui suit vient du manuel (référence v2.1) : DRIVE (5 =
unité) règle le niveau dans les amplis d'harmoniques ; MAS (2e ou 3e harmonique, centré sur le
haut-médium), SAT (saturation riche, sature plus tôt) et HEX (distorsion profonde) se combinent
et sont rangés du plus de marge au moins de marge ; CURVE (actif par défaut) est une pré- /
désaccentuation qui fait saturer le grave plus tard ; SAT FEED / DRY FEED mélangent le chemin
saturé et le signal sec. **Les topologies sont déduites** :

- ampli de drive discret : étage classe A (toujours dans le chemin) ;
- MAS 2 : étage classe A asymétrique (H2), MAS 3 : paire différentielle à BJT
  (ΔIc = It·tanh(v / 2VT), H3), entre une préaccentuation +6 dB à 2,8 kHz et son inverse exact ;
- SAT : écrêteur à diodes asymétrique (1 diode d'un côté, 2 en série de l'autre), intégré en
  implicite ;
- HEX : inverseur CMOS CD4069UB non bufferisé monté en ampli (gain 21, 9 V, dissymétrie P/N),
  bande passante ~12 kHz ;
- CURVE : réseau RC en plateau, −10,5 dB sous ~150 Hz avant le bloc, l'inverse après.

Le compresseur, les filtres résonants et l'EQ du 8755 ne sont pas repris : la tranche SSL
assure déjà ces rôles.

## Commandes

- **INPUT** : TRIM ±12 dB, DRIVE 0…+36 dB (LED de chauffe des transistors), HPF OFF / 16…350 Hz.
- **EQUALISER** : IN, HF / HMF / LMF / LF (±15 dB), fréquences, Q des médiums, BELL pour HF/LF,
  G-TYPE.
- **BUS COMPRESSOR** : IN, THRESHOLD −20…+20 (0 = coude à −15 dBFS crête), RATIO 2 / 4 / 10 /
  LIMIT, ATTACK 0,1…30 ms, RELEASE 0,1 / 0,3 / 0,6 / 1,2 s / AUTO, MAKE-UP 0…+20 dB, SC HPF
  (extension moderne, détecteur seulement), MIX (compression parallèle). VU-mètre à aiguille
  (balistique d'un cadre mobile) et courbe de transfert statique avec le niveau live.
- **HARMONICS** : IN, DRIVE 0…10, MAS (MAS 2 / OFF / MAS 3), CURVE, SAT, HEX, SAT FEED, DRY FEED.
- **OUTPUT** : crêtemètres IN / OUT, CLIP, OUTPUT −24…+12 dB, CEILING −12…0 dBFS.
- **En-tête** : programmes, OVERSAMPLING, TOLERANCE (écarts G/D des composants), NOISE (souffle
  du bus à −100 dBFS, désactivé par défaut).

Programmes d'usine : Init, Bus Glue 4:1, Gentle Master 2:1, Parallel Punch 10:1, Limiter Loud,
Transistor Limit, 8755 MAS Sheen, 8755 SAT Parallel, 8755 HEX Crush Blend. Les réglages de
session (paramètres + programme courant) sont dans l'état du projet Ableton.

## Mesures (`build/mfx_test`)

| mesure | résultat |
|---|---|
| ratios statiques (coude à −15 dBFS) | 1,97 / 3,92 / 9,78 / 38,5 (LIMIT) |
| réduction mesurée sur sinus 1 kHz vs régime établi, 4:1 | 3,5 / 7,1 / 10,7 dB pour 3,6 / 7,4 / 11,1 dB |
| attaque (63 %, boucle fermée) | 0,1 → 0,67 ms · 1 → 1,3 ms · 3 → 3,3 ms · 10 → 9,3 ms · 30 → 24,7 ms |
| release (retour à 37 %) | 0,1 → 80 ms · 0,3 → 117 ms · 0,6 → 224 ms · 1,2 → 411 ms · AUTO → 294 ms |
| THD tranche neutre, −6 dBFS | 0,047 % (H2 −67 dB) |
| VCA à 12 dB de réduction | 0,098 % (H3 −61 dB) |
| DRIVE 0 / +18 / +36 dB, −6 dBFS | 0,05 % / 0,38 % / 5,7 %, H2 dominant |
| 8755 à DRIVE 5, −12 dBFS | MAS 2 0,49 % (H2) · MAS 3 0,12 % (H3) · SAT 0,85 % · HEX 7,5 % |
| limiteur + CLIP, crêtes d'entrée +7,5 dBFS | sortie ≤ −0,3 dBFS en 1x / 2x / 4x |
| latence (impulsion) | 0 / 55 / 61 échantillons = latence reportée |
| CPU (48 kHz, Apple Silicon, programme Init) | 2,6 % (1x) · 5,5 % (2x) · 10,6 % (4x) d'un cœur |

Note sur l'AUTO : avec les valeurs du schéma, le 6µ8 ne se charge que pendant une compression
soutenue et allonge alors la fin du release (787 ms → 813 ms pour revenir sous 0,5 dB) ; la
dépendance au programme est réelle mais discrète, c'est le comportement du réseau.

## Compilation

JUCE et madronalib viennent de `../evoPlugin/libs` (à changer avec `-DMFX_LIBS=...`). Les
Command Line Tools suffisent :

```
cmake -S . -B build -G "Unix Makefiles" -DCMAKE_BUILD_TYPE=Release
cmake --build build -j8
```

Le VST3 et l'AU sont copiés dans `~/Library/Audio/Plug-Ins` (AU validé par `auval -v aufx Mfx1 Rnod`).

## Outils

| outil | vérifie |
|---|---|
| `build/mfx_test` | équations des composants, latence, null test, courbes statiques, temps, THD, plafond du limiteur, NaN, CPU |
| `build/mfx_render <dossier> [entrée.wav] [0\|1\|2]` | rendu WAV 32 bits de chaque programme (mix de test intégré si pas d'entrée), latence compensée |
| `build/mfx_hosttest_artefacts/Release/mfx_hosttest` | chargement du VST3 comme un hôte : paramètres, programmes, latence 2x / 4x / 1x, audio, état, éditeur |
| `build/mfx_snapshot_artefacts/Release/mfx_snapshot out.png [programme]` | capture PNG du panneau après passage d'un signal |

## Sources

- Schéma du clone Gyraf des cartes SSL 82E26 / 82E27 (valeurs de temporisation, CV, VU-mètre) :
  https://www.gyraf.dk/gy_pd/ssl/ssl.htm
- Analyse du détecteur (diodes 1N4148, déséquilibre du redresseur, largeur de coude, loi
  −20 dB/V du 202X) : https://github.com/chijenpeng/classic-bus-compressor
- Manuel Overstayer Modular Channel 8755DS/DM (référence v2.1) et banc d'essai Tape Op #124.
