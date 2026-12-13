# MetaSynth (RNODE)

Synthé VST3 / AU / Standalone inspiré de l'architecture du *Metaphysical Function*
(Reaktor), avec la modélisation analogique d'evoPlugin. À la place des automations
enregistrées du Metaphysical, chaque fader a une **courbe dessinée** jouée à sa propre
fréquence, comme un oscillateur à table d'onde mais pour l'automation.

## Architecture

- **Sections A et B** (identiques) : 3 sinus en chaîne FM 3 → 2 → 1, triangle, pulse
  bipolaire à largeur variable (polyBLEP / polyBLAMP 4 points), bruit, drive (tanh
  ADAA), filtre analogique (cascade OTA 24/12 dB d'evoPlugin, résolue sans retard dans la
  boucle de résonance, ou SVF passe-bande / passe-haut saturé), niveau et panoramique.
- **Matrice de hauteur** : chaque oscillateur suit le clavier (KEY) ou reste sur la
  *Drone Note*.
- **A/B** : crossfade + ring mod. **DIST** : l'étage de distortion de l'Evolver (repris
  d'evoPlugin, identique échantillon par échantillon), par voix après le VCA : drive tanh
  jusqu'à +40 dB (anti-repliement ADAA, gain de sortie 0,8) et son noise gate intégré
  (détecteur de crête très rapide, maintien 25 ms, seuils −48 / −54 dB, ouverture 0,5 ms,
  fermeture 10 ms) qui hache la fin des queues en craquements comme sur la machine. Le
  signal d'une voix est amené au niveau d'une voix d'Evolver (+12 dB) pour que drive et gate
  réagissent pareil. Adapté pour les courbes : quantité rampée par échantillon, entrée en
  fondu sur 0…2 %, gate sur le canal le plus fort (le pan vient avant ici). **Resochord** : 6 résonateurs accordés sur un accord
  (16 accords). Son niveau est aligné en continu sur celui du signal direct : le MIX
  fonctionne comme une balance, sans perte de gain (mesuré à ±0,6 dB). **Delay** stéréo
  ping-pong, **reverb** FDN 8 lignes.
- **Microtuning** (comme sur evoPlugin) : 12-TET, juste 5 et 7-limit, pythagoricien,
  mésotonique 1/4, Werckmeister III, Kirnberger III, Vallotti, harmonique, maqam Rast, Slendro,
  Pelog, 24/19/31-EDO, Bohlen-Pierce, fichiers Scala (.scl + .kbm), MTS-ESP et SysEx MIDI
  Tuning Standard. Tonique au choix. L'accordage s'applique à tous les oscillateurs, à la
  Drone Note, au suivi de clavier du filtre et aux accords du Resochord. Section TUNING dans
  l'en-tête ; EDIT ouvre le chargement Scala et l'écart en cents de chaque note.
- **Côté analogique** (d'evoPlugin) : chemin CV à 1,5 kHz avec quantification et bruit
  (CV NOISE), dérive des oscillateurs (DRIFT), tolérances par voix, moteur suréchantillonné
  1x / 2x / 4x / 8x (4x par défaut).
- **Mémoire** : condensateur de liaison entre mélangeur et filtre (1 µF dans 47 kΩ, valeurs supposées),
  chargé par les sons forts ou saturés, retour en 47 ms. L'ancienne EQ de sortie est retirée (aucun
  circuit ne la justifiait). À Analog 100 : niveau −0,25 à −0,10 dB, CPU +0,6 à +0,8 % ; Analog 0
  identique au bit près (`meta_warmbench cpu|hash|level`).
- L'*Analog Character* est toujours à 100, sans potard ni automation ;
  « Analog 0 » n'existe que dans le moteur, pour les mesures.
- **Jeu** : Mono ou Poly (8 voix). Le son ne sort que sous gate MIDI.

## Qualité du moteur

Mesurée par `build/meta_quality` (rendus de test à chaque facteur de suréchantillonnage,
comparés à un rendu de référence à 16x) :

- **Filtre** : chaque étage OTA est un intégrateur trapézoïdal, la boucle de résonance est
  résolue dans le même échantillon et chaque tanh est linéarisé puis affiné (2 itérations).
  La fréquence de coupure et la résonance restent justes jusqu'en haut du spectre audio, et
  le son ne dépend plus du réglage OVERSAMPLE : l'auto-oscillation reste à la même hauteur
  de 1x à 16x (avant : ±150 cents selon le réglage, plus d'auto-oscillation au-dessus de
  4 kHz en 2x). Écart à la fonction de transfert analogique : < 0,5 dB en 4x.
- **Oscillateurs** : phase en double précision (hauteur exacte même très grave, en 8x),
  triangle et pulse corrigés par des polyBLEP / polyBLAMP 4 points (spline cubique) dès que
  le moteur est suréchantillonné. Repliement d'un pulse en Do 7 : −72 dB en 4x (−53 dB avant
  en 2x), triangle −129 dB.
- **CV** : la coupure et le niveau sont interpolés dans chaque bloc de contrôle (plus
  d'escalier à 1,5 kHz sur une courbe rapide). Phases des courbes en double précision.
- **Automation sans clic** : la sortie de chaque courbe est adoucie sur 5 ms (les sauts
  dessinés restent des sauts à l'oreille ; les hauteurs et les faders à crans ne sont pas
  lissés). Dans la reverb, les gains de réinjection (SIZE) et l'amortissement glissent sur
  20 ms au lieu de changer par paliers ; reverb et Resochord continuent de tourner quand une
  courbe pilote leur MIX (pas de queue figée qui revient) et se vident quand ils sont coupés.
  Vérifié par `meta_quality --clicks`.
- **Resochord** : chaque corde est accordée avec le retard de phase exact de son
  amortissement ; une corde aiguë reste une corde même très amortie. Delay et reverb en
  interpolation cubique.
- **Distortion (DIST)** : repliement d'un sinus en Do 6 à +40 dB de drive : −69 dB en 4x,
  −100 dB en 8x. Coût : ~+25 % de CPU quand elle est active (log cosh en double
  précision, comme sur evoPlugin). `meta_quality --dist` la compare à l'étage d'evoPlugin.
- **Limites connues** : une FM très poussée (au-delà de ~70 % dans l'aigu) produit un
  spectre de plusieurs centaines de kHz qui se replie à tout suréchantillonnage raisonnable ;
  le drive et les tanh du filtre gagnent encore ~6 dB par doublement (8x).

CPU (Apple M2, 8 voix, les deux sections et tous les effets actifs) : 10 % d'un cœur en 1x,
14 % en 2x, 26 % en 4x, 52 % en 8x. Un son courant consomme bien moins.

## Courbes dessinées

L'icône sous chaque fader montre sa courbe ; un clic ouvre l'éditeur.

- **Points** : clic = ajouter, glisser = déplacer, double-clic / clic droit = supprimer,
  glisser les petits cercles (ou Alt + glisser) = courber. Maj = sans aimantation.
- **Pencil** : dessin libre, ou en marches avec une grille.
- **Mode** : *Absolute* (la courbe remplace le fader, DEPTH < 100 mélange les deux) ou
  *Relative* (autour de la position du fader).
- **Trigger** : *Free* (boucle, les vitesses au tempo suivent la position du morceau),
  *Retrig* (redémarre à chaque note), *One-shot* (joue une fois par note, comme une
  enveloppe).
- **Rate** : de 10 min à 40 Hz par cycle, ou au tempo (de 64 mesures à 1/32, pointé,
  triolet).
- Formes prêtes, inversion, retournement, copier / coller entre faders, `<` `>` pour passer
  d'un fader à l'autre.

## Presets

Les programmes d'usine viennent en premier, puis les presets utilisateur (fichiers
`.metapreset` qui contiennent les faders, les courbes **et** la gamme Scala éventuelle) dans
`~/Library/Audio/Presets/metaSynth/MetaSynth`. Boutons SAVE AS / REPLACE / DEL ; Program
Change MIDI et Bank Select (CC0) sont pris en charge. L'état du projet DAW contient aussi
les courbes.

## Compilation

Le projet utilise JUCE et le code Mutable Instruments de `../evoPlugin/libs` (à changer
avec `-DMETA_LIBS=...`). Les Command Line Tools suffisent :

```
cmake -S . -B build -G "Unix Makefiles" -DCMAKE_BUILD_TYPE=Release
cmake --build build -j8
```

Le VST3 et l'AU sont copiés dans `~/Library/Audio/Plug-Ins`.

## Tests

| outil | vérifie |
|---|---|
| `build/meta_curvetest` | lecture des courbes (vitesse, modes, profondeur, Retrig / One-shot, tempo, faders à crans), gate, hauteurs jouées selon l'accordage, balance du Resochord, précision du moteur (auto-oscillation identique en 2x / 4x / 8x, hauteur exacte, cordes du Resochord justes) |
| `build/meta_quality <dossier>` | rendus WAV flottants des sons critiques à 1x…16x (repliement, filtre, hauteur), CPU ; `--filters` : filtre seul face au modèle analogique ; `--clicks` : clics d'automation sur chaque fader (code de sortie = clics trouvés) ; `--dist` : distortion face à l'étage d'evoPlugin (écart, gate) et niveau des voix à son entrée |
| `build/meta_render <dossier>` | rendu WAV des programmes d'usine, niveaux, NaN, CPU |
| `build/meta_presettest_artefacts/Release/meta_presettest` | sauvegarde, chargement, REPLACE, programmes d'usine protégés, état DAW |
| `build/meta_hosttest_artefacts/Release/meta_hosttest` | chargement du VST3 comme un hôte : paramètres, audio, état, éditeur |
| `build/meta_snapshot_artefacts/Release/meta_snapshot out.png [prog] [fader]` | captures PNG du panneau et de l'éditeur de courbe |
