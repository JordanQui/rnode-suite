# ClapSynth (RNODE CLP-1)

La piste **Clap** de la boîte à rythmes **MDM1** (studio, `modules/drums.scd`) devient un plugin VST3 / AU / Standalone : ses 14 moteurs, les profondeurs de vélocité et de molette sur chaque réglage, l'aftertouch sur le VCA, la tranche de la table de mixage. L'interface est celle de RNODE. Le back end est celui de la suite : étage chaleur analogique, distortion de l'Evolver, microtuning, suréchantillonnage.

## Les 14 moteurs

Ce sont ceux de `~drumSynthOptions[4]`, avec les mêmes index, plages, courbes et valeurs par défaut que `~drumSynthCatalog`. Le menu les range par famille.

| Famille | Moteur | Modèle |
|---|---|---|
| Claps | Burst Clap | 1 à 8 mains + une queue, un filtre par main |
| | Dly Clap | les mains dans 4 peignes dont le temps suit un LFO (jusqu'à l'audio) |
| | LFO Clap | un LFO en rampe fait les mains, sa vitesse est enveloppée |
| | Ring Clap | bande de bruit modulée en anneau : un clap accordé, qui se joue au clavier |
| | Grain Clap | chaque main libère un nuage de micro-résonances |
| | Spring Clap | les mains à travers 12 allpass secoués par un LFO |
| | Vox Clap | 3 formants, la voyelle glisse d'une main à l'autre |
| | Crush Clap | rééchantillonnage et quantification balayés |
| Rims | Rimshot | paire 808, étage transistor, cercle, peau, timbre |
| | Modo Rim | kit acoustique : cross-stick ↔ rimshot |
| Chaos | Henon, Logistic | attracteur de Hénon dans 5 modes ; map logistique en FM |
| Mutable | Plaits Modal, Braids Bell | le résonateur modal de Plaits ; STRUCK BELL de Braids en virgule fixe |

Choisir un moteur charge ses valeurs par défaut et remet les profondeurs VEL / MW à 0.

Différences avec la MDM1 :
- Tous les moteurs accordés jouent leur hauteur de référence en **C4 (60)**.
- Les claps de bruit ignorent la note, comme dans la MDM1, mais **Tune** et le pitch bend déplacent leur couleur.
- Plaits Modal n'a pas le réglage LPG : il n'agit pas sur ce moteur.
- Henon est baissé de 23 dB : dans la MDM1, il sort à +23 dBFS en crête.

## Body : deux sinus dans chaque main

Ajout par rapport à la MDM1 (`src/dsp/Body.h`). Le bruit seul est mince : dans les 8 moteurs de la famille Claps, chaque main frappe aussi deux sinus, harmoniques d'une même hauteur.

- **Pitch** : hauteur de l'harmonique 1 en C4, 40 Hz à 4 kHz. Elle suit le clavier (Key Track), Tune et le pitch bend, alors que le bruit ignore la note.
- **Sine 1 / Sine 2** : l'harmonique (1 à 16, cases à cliquer) et le niveau de chacun.
- **Length** : durée des sinus après chaque main, 1 à 60 ms.
- **Bend** : balayage de hauteur à chaque main, jusqu'à 2 octaves.
- **Climb** : chaque main joue n harmoniques plus loin, le clap monte ou descend la série. Les cases éclairées faiblement montrent le trajet.
- **FM 2>1** : le sinus 2 module le sinus 1, même avec Level 2 à 0.

La queue n'alimente jamais les sinus. Ils rejoignent le bruit juste avant le tanh du moteur, après les peignes et le ressort, pour ne pas s'y étaler. Seul Crush Clap les rééchantillonne avec le bruit. Mesuré avec les composants idéaux, niveaux à 100 % : ce qu'ils ajoutent est au moins 60 dB plus bas après 100 ms que pendant les mains.

Les deux niveaux à 0 redonnent le moteur MDM1 bit à bit (49 sons comparés à la version précédente). Un projet enregistré avant cet ajout s'ouvre avec les sinus à 0. Choisir un moteur ne change pas les réglages Body. Coût : environ +1 à +3 % d'instructions, +7 % au pire parmi les sons mesurés (Harmonic Ladder).

## Étage chaleur, toujours actif

Il n'y a pas de potard Analog : le caractère analogique tourne en permanence, au niveau « 100 » de la suite.

- **Ampli de ligne** (`src/dsp/LineAmp.h`) : le circuit du KickSynth, un étage à transistor en classe A avec la mémoire de son condensateur d'entrée. Il porte la somme des frappes, avant la tranche, et reçoit le plein niveau de la MDM1 comme dans le KickSynth. Le détail du circuit est dans l'en-tête du fichier et dans le README du KickSynth.
- **VCA OTA** par frappe (tanh décalé), et genou doux devant la distortion quand elle est active.
- **Tolérances de composants** : accord, filtres des mains, espacement et durée des mains, vitesse des LFO, plus une dérive lente.

Effet mesuré sur une frappe forte (queue longue) : crête négative plus basse que la positive (0,73 contre 0,89 sur Burst Clap), et 0,7 à 1,2 dB de niveau en moins.

CPU (`clp_warmbench cpu`, doubles croches à 140 BPM, 4x, 48 kHz) : 0,8 à 5,6 % d'un cœur selon le son d'usine. L'étage chaleur coûte 0,12 à 0,24 point de cœur, soit environ +9 % en moyenne sur le moteur optimisé. L'accélération du rééchantillonneur 48 kHz → 4x (sommes en parallèle, écart maximal 4·10⁻¹⁶) fait plus que le compenser : le total **avec** chaleur est 22 % sous celui du moteur sans chaleur avant cette optimisation.

## Tranche, distortion, jeu

- **Spread**, **EQ 4 bandes**, **Haas**, **Pan** : la tranche `\drumStrip`. Au repos, EQ, Haas et Pan sont court-circuités.
- **Distortion** de l'Evolver avec son noise gate, par frappe. 0 = off, 1 = gate seul.
- **Choke** : une nouvelle frappe ferme la précédente. **Poly** : chaque touche a la sienne.
- **AT Depth / AT Hit** : la pression tient le son (+) ou l'étouffe (−), tant que le moteur produit encore quelque chose.
- Une note de durée nulle joue quand même : le gate reste ouvert 2 ms au moins.
- **Model Rate** : *MDM1 48k* = les moteurs à 48 kHz, comme au studio. *HD* = moteurs suréchantillonnés, avec moins de repliement et un peu plus d'aigu.

## Vérification

Références : les SynthDefs de `drums.scd` rendus hors ligne par scsynth (48 kHz, réglages par défaut, 12 frappes). Comparaison en *MDM1 48k*, composants idéaux (`Engine::setIdeal`, réservé aux tests), sinus des mains à 0.

| | Résultat |
|---|---|
| Niveau (150 premières ms) | 14 moteurs à 0,4 dB près |
| Henon | résidu −110 dB (même orbite chaotique) |
| Braids Bell | résidu −71 dB |
| Logistic | résidu −39 dB |
| Plaits Modal | résidu −27 dB |
| Moteurs à bruit | spectre moyen à environ 1 dB par octave au-dessus de 200 Hz (12 frappes tirées au hasard de chaque côté) |

Seuls les réglages par défaut ont été comparés au studio. Aux extrêmes, les tests vérifient seulement que le son reste fini et sous 0 dBFS. Dans les LFO de Dly, Spring et Crush, le mélange rampe / carré (Shape entre 50 et 75 %) garde un petit écart avec SuperCollider, probablement un décalage d'un échantillon sur les fronts.

Comportements de scsynth reproduits : coefficients des BPF / Ringz modulés glissant par blocs de 64 échantillons, AllpassC muet tant que sa ligne est vide, premier échantillon vu deux fois par les filtres (Rimshot, Modo Rim), enveloppe sans attaque muette sur son premier échantillon.

## Compiler

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j8
```

Les bibliothèques sont celles de `../evoPlugin/libs`. Outils : `clp_render` (rendu WAV), `clp_selftest`, `clp_warmbench`, `clp_snapshot`. Presets : `~/Library/Audio/Presets/RNODE/ClapSynth`.
