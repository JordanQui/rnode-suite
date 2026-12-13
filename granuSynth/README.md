# GranuSynth (RNODE)

Synthé granulaire VST3 / AU / Standalone inspiré du Tasty Chips GR-1 et du GR-2 (manuel :
`GR-2 Manual 1.8.g.pdf`), sur la modélisation analogique d'evoPlugin / metaSynth et avec
l'interface RNODE (panneaux sombres, accent rose, cyan pour ce qui bouge).

## Base de données de samples

- Colonne de gauche : tous les fichiers audio du dossier (`samples/` par défaut, sous-dossiers
  compris : WAV, AIFF, FLAC, OGG, MP3, M4A, CAF). Recherche, durée, miniature de forme d'onde,
  `<` `>` pour passer d'un sample à l'autre. Un fichier illisible (ex. `10 0011 …aif`, 0 octet)
  est marqué ERR.
- FOLDER change de dossier (mémorisé dans `~/Library/Application Support/RNODE`).
- Un fichier audio glissé sur l'écran est chargé. Le chargement se fait en arrière-plan ; une
  nouvelle instance prend d'elle-même le premier sample du dossier.
- Au chargement : niveaux /2 et /4 filtrés (les grains joués vers l'aigu ne replient pas),
  aperçu pour l'écran, normalisation à −1 dBFS (NORMALIZE).

## Écran

Forme d'onde du sample, POSITION (ligne rose, clic / glisser pour la placer), zone de SPRAY
autour de la tête de lecture, tête de SCAN de chaque voix, grains en cyan (taille = niveau de
la fenêtre). En mode spectral : blocs FFT lus et spectre de sortie.

## Moteur granulaire (GR-1 / GR-2)

| contrôle | rôle |
|---|---|
| POSITION / SPRAY | centre et dispersion (cubique) du départ des grains |
| SCAN | vitesse de défilement −2x … +2x ; SCAN KEY : Key / Legato / Free |
| SCAN SYNC TEMPO / division | le sample entier parcouru en une division (64 mesures … 1/16) au tempo du DAW : une boucle de N mesures reste en place. SCAN KEY Free = calé sur la position du morceau, Key / Legato = repart à la note ; le signe de SCAN donne le sens (FWD / REV), la colonne SCAN de la matrice avance par divisions |
| PAN SPRAY | dispersion stéréo des grains |
| SIZE / RATE | 5 ms – 5 s, 0,2 – 500 grains/s ; l'écran affiche `density = rate x size` |
| SYNC DAW / division | grains calés sur le tempo et la position du morceau (2 mesures … 1/256, pointés, triolets), toutes les voix sur la même grille ; transport arrêté : l'horloge continue au tempo de l'hôte. La colonne RATE de la matrice avance par divisions |
| DIRECTION | part de grains joués à l'endroit (FWD) ou à l'envers (REV) |
| PITCH SPRAY | hauteur aléatoire par grain (± 12 demi-tons) |
| WINDOW TILT / CURVE | forme de la fenêtre : pic à gauche / à droite, creuse → cloche → carrée |
| COMPRESS | compensation du nombre de grains (1 / √density) |

64 grains par voix, centrés sur leur position ; la hauteur suit la voix en continu (bends MPE
immédiats).

## Moteur spectral (vocodeur de phase, GR-2)

ENGINE = Spectral remplace la section GRAIN. Pas de grains : des blocs FFT lus à la tête de
lecture, recouvrement 75 %.

| contrôle | rôle |
|---|---|
| FFT | 512 … 8192 |
| THRESH | seuil d'amplitude : ne garde que les partiels les plus forts (sifflant) |
| PH SMEAR | phase aléatoire : les transitoires deviennent une bouillie |
| AMP SMEAR | + flou du spectre, − contraste (affûtage) |
| FREEZE | gel progressif, une entrée plus forte remplace le gel |
| BEND | gauchissement exponentiel des fréquences autour de 1 kHz |
| FOLD | décalage de fréquence replié à 0 / Nyquist (métallique) |
| FORMANT / F. LOCK | décalage de formants, enveloppe spectrale gardée quand la hauteur bouge |
| SPEC WIN | applique la fenêtre TILT / CURVE au spectre |

La hauteur du clavier transpose sans changer le temps : les pics sont déplacés avec leur
région (phase verrouillée, suivie de bloc en bloc).

## LFO

2 LFO (sinus, triangle, dents de scie, rampe, carré, S&H, aléatoire lissé), RATE libre 0,02 –
40 Hz ou SYNC au tempo (16 mesures … 1/32, pointés, triolets). Sans KEY, le LFO est commun aux
voix et calé sur la position du morceau ; avec KEY, il repart à chaque note (au tempo si SYNC).

## Matrice de modulation (grille) et MPE

Lignes = sources : LFO 1, LFO 2, AUX ENV, MOD WHEEL, VELOCITY, KEY, BEND (X), PRESSURE (Z),
TIMBRE (Y, CC74), RANDOM. Colonnes = destinations : POS, SPRAY, SCAN, SIZE, RATE, PITCH
(100 % = 1 octave), PAN, THRESH, SMEAR, FREEZE, FOLD, CUTOFF, RESO, LEVEL.

- Glisser une cellule vers le haut / le bas (Maj : fin), double-clic = 0, clic droit = valeurs.
- Les étiquettes des lignes montrent la valeur des sources, les cellules s'allument quand elles
  agissent, les potentiomètres modulés ont un arc et un point cyan.
- Son d'init : MOD WHEEL → POSITION +50, PRESSURE → CUTOFF +25, TIMBRE → SPRAY +30.
- PLAY MODE : MPE (défaut : canal 1 = maître, bend / pression / CC74 par note, MPE BEND
  = 48 demi-tons), Poly (aftertouch polyphonique accepté) ou Mono (glide). 16 voix ; une note
  rejouée reprend sa voix et son enveloppe (« pile-up » du GR-2).

## Partie analogique (d'evoPlugin / metaSynth)

Par voix, suréchantillonné 1x / 2x / 4x (OVERSAMPLE) : drive à saturation ADAA, filtre OTA
24 / 12 dB ou SVF passe-bande / passe-haut sur une CV de coupure bruitée (CV NOISE), VCA sur
une CV quantifiée, tolérances différentes entre voix et entre gauche / droite, dérive de
hauteur (DRIFT). Puis delay ping-pong, reverb FDN et l'écrêtage doux de sortie. Le son ne sort que
sous gate MIDI.

Le mélangeur est couplé au filtre par un condensateur (1 µF dans 47 kΩ, valeurs supposées) : un son
fort ou saturé y laisse une charge qui décale le point de travail du filtre, puis revient en 47 ms.
L'ancienne EQ de sortie d'evoPlugin (+0,6 dB vers 90 Hz, −1 dB au-dessus de 14 kHz) est retirée :
aucun circuit ne la justifiait. Analog 0 est identique au
bit près ; CPU +0,3 à +1,7 % à Analog 100 (`granu_warmbench cpu|hash|level`).
L'*Analog Character* est toujours à 100, sans potard ni automation ; « Analog 0 » n'existe que dans le moteur, pour les mesures.

Microtuning comme evoPlugin / metaSynth (gammes historiques, EDO, Scala, MTS-ESP).

## Presets

12 programmes d'usine (dont Grid Stutter et Tempo Scan : grains, scan et LFO au tempo) (sans sample : celui choisi reste), puis les presets utilisateur
(`.granupreset` : paramètres, matrice, sample, gamme Scala) dans
`~/Library/Audio/Presets/RNODE/GranuSynth`. SAVE AS / REPLACE / DEL, Program Change + Bank
Select. L'état du projet DAW contient le sample, le dossier et la gamme.

## Précision 64 bits

Tout le moteur calcule en double (grains, vocodeur de phase avec une FFT double —
vDSP sur Apple, radix-2 ailleurs —, matrice, partie analogique, effets). Le plug-in
annonce le traitement 64 bits : un hôte VST3 qui le propose lui passe des tampons
double directement ; sinon (AU, hôtes float) le rendu double est arrondi en float à la sortie.
Les samples restent stockés en float (sans perte pour des fichiers jusqu'à 24 bits)
et sont lus en double. Les paramètres de l'hôte restent en float (format JUCE / VST3).

## Compilation

JUCE, madronalib et le client MTS-ESP viennent de `../evoPlugin/libs` (`-DGRANU_LIBS=...`).
Les Command Line Tools suffisent :

```
cmake -S . -B build -G "Unix Makefiles" -DCMAKE_BUILD_TYPE=Release
cmake --build build -j8
```

Le VST3 et l'AU sont copiés dans `~/Library/Audio/Plug-Ins`.

## Tests

| outil | vérifie |
|---|---|
| `build/granu_test_artefacts/Release/granu_test` | suréchantillonnage, mip-maps, fenêtres, hauteur des grains et du vocodeur, density, grains au tempo (nombre, calage sur la grille, triolets, transport arrêté, divisions modulées), LFO et scan au tempo (calés sur le morceau, relancés par la note, sens inverse), mod wheel → position, MPE par canal, seuil spectral, toutes les tailles FFT, processeur 64 bits (chemin float = rendu double arrondi), changements de sample en jeu, CPU, base de données, chargement en arrière-plan, presets, état DAW |
| `build/granu_render_artefacts/Release/granu_render <dossier> [sample]` | rendu WAV des programmes d'usine avec expression MPE, niveaux, CPU |
| `build/granu_hosttest_artefacts/Release/granu_hosttest` | chargement du VST3 comme un hôte : paramètres, son (float et 64 bits), état, éditeur |
| `build/granu_snapshot_artefacts/Release/granu_snapshot out.png [sample]` | captures PNG (granulaire, spectral, tuning) |
| `auval -v aumu Grn1 Rnod` | validation de l'AU |
