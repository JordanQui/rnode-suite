# KryptSynth (RNODE KRYPT)

Sampler granulaire à pads VST3 / AU / Standalone inspiré de **Krypt** (Native Instruments, Reaktor
Electronic Instruments 2). Dans Krypt, un sampler granulaire à 6 voix donne à chaque voix son sample et
ses propres valeurs de 8 paramètres « dynamiques » (sample, pitch, speed, grain, pan, cutoff, taille et
niveau de reverb), modulés par la vélocité et deux LFO. Ici, les voix deviennent **16 pads joués par 16
notes MIDI**. Une note rappelle le sample de son pad, la partie choisie (**START → END**) et tous les
réglages de ce pad. Il n'y a pas de séquenceur intégré : les notes viennent du DAW ou d'un contrôleur.
Interface RNODE et briques de granuSynth (base de samples, presets, look).

## Pads et notes

- 16 pads mappés sur 16 notes consécutives à partir de **PAD 1 NOTE** (par défaut C1 = 36 →
  D#2 = 51, la plage d'un Drum Rack Ableton / Maschine). Pad 1 en bas à gauche.
- Une note = le pad, son sample et ses réglages. Les autres notes sont ignorées.
- Un pad est un canal Krypt, donc monophonique : un nouveau coup coupe le précédent en 3 ms.
- **NOTE OFF** : *One Shot* (le coup va au bout de sa sélection ou de son DECAY) ou *Gate* (un note
  off fait un fondu de 30 ms).
- Clic sur un pad : sélection + écoute. Plus on clique haut sur le pad, plus la vélocité est forte (et
  les modulations de vélocité avec). Clic droit : charger un fichier, sample aléatoire, suivant /
  précédent, vider, mute, solo.

## Sélection START → END

Chaque pad ne joue que la partie de son sample comprise entre **START** et **END**. Les deux boutons
affichent leur position en secondes ; END à fond = jusqu'au bout du sample. Sur la forme d'onde du pad :

| geste | effet |
|---|---|
| glisser un marqueur **S** / **E** | le déplace (START ne dépasse jamais END : l'autre suit) |
| glisser ailleurs | sélectionne une nouvelle zone |
| clic | amène le marqueur le plus proche à cet endroit |
| Maj + glisser dans la sélection | fait glisser la sélection entière |
| molette / pincement | zoom autour de la souris ; Maj + molette ou défilement horizontal : déplacement |
| double-clic, **ZOOM** / **FIT** | zoom sur la sélection / tout le sample |
| Alt + clic, **PLAY** | joue le pad ; clic droit : menu |

- Zoomé, la forme d'onde est calculée sur les échantillons eux-mêmes. Une barre en bas montre la
  partie visible.
- Sous la forme d'onde : START, END et la durée de la sélection, en secondes.
- La lecture s'arrête net sur END, avec un fondu de 1,5 ms pour éviter le clic. Un START au milieu
  du sample a le même fondu ; un START à 0 garde l'attaque intacte.
- **REVERSE** joue la sélection de END vers START (la flèche indique le sens). Un SPEED négatif la
  joue aussi à l'envers, depuis sa fin.
- Quand la vélocité ou un LFO déplacent START, toute la sélection glisse et garde sa longueur ; avec
  END à fond, elle va jusqu'au bout du sample.
- En **Slice**, START choisit une slice et END tombe sur un bord de slice : le coup joue un nombre
  entier de slices.

## Réglages d'un pad (tous automatisables, `p01_…` à `p16_…`)

| réglage | rôle |
|---|---|
| MODE | **Grain** : lecteur granulaire, SPEED et PITCH indépendants. **Slice** (mode *Offset* de Krypt) : le sample est une boucle calée sur le tempo du morceau, découpée en SLICES ; START choisit la slice. **Tape** : sampler classique, vitesse et hauteur liées |
| START*, END | la partie jouée (voir plus haut) |
| PITCH* | ±24 demi-tons |
| SPEED* | −2x … +2x, 0 = gel (FREEZE) ; négatif = la tête recule |
| GRAIN* | taille des grains, 4 ms – 1 s |
| PAN*, CUTOFF* | panoramique ; passe-bas 12 dB (20 Hz – 20 kHz, transparent à fond) |
| REV SIZE*, REV SEND* | la reverb du pad : chaque pad a sa propre reverb FDN, comme chaque voix de Krypt |
| SLICES, LOOP | Slice : nombre de slices (2 … 64, *Quan* de Krypt) ; longueur de la boucle (*Auto* = le nombre de temps en puissance de 2 qui met le sample entre 85 et 170 BPM ; ex. 7,38 s = 16 temps à 130 BPM) |
| REVERSE | lit la sélection à l'envers |
| LEVEL, DECAY | niveau ; décroissance exponentielle 10 ms – 10 s, HOLD = jusqu'au bout |
| RESO, F.ENV, F.DECAY | résonance ; enveloppe de filtre (±6 octaves) et sa décroissance |
| MUTE, SOLO | comme sur Krypt |

\* = les 8 paramètres dynamiques : valeur du pad + vélocité + LFO.

COPY / PASTE / TO ALL copient les réglages d'un pad vers un autre ou vers les 16 pads.

## Moteur granulaire

Une tête de lecture avance dans la sélection à SPEED et des grains la lisent à PITCH. Chaque grain est
lancé toutes les demi-longueurs de grain, avec des rampes en cosinus surélevé (SMOOTH) dont les
chevauchements font exactement 1. À speed 1 et pitch 0, le sample sort donc intact, attaque comprise
(le premier grain démarre à pleine amplitude), à −138 dB près. Hors de ce cas, on retrouve le grain
de Krypt : à pitch ≠ 0, les grains sans alignement de phase déplacent une note tenue d'au plus la
moitié de la cadence des grains, et les grains longs lissent.

Réglages globaux (*statiques* de Krypt) : TUNE, P-JTR (hauteur aléatoire par grain), T-JTR (position
aléatoire par grain), SMOOTH (grains durs → doux), VEL > LVL, NORMALIZE, reverb MIX / DAMP, VOLUME.

## Ampli de ligne

La somme des pads traverse, avant le volume, un ampli de ligne à transistor modélisé comme un circuit
(`src/dsp/LineAmp.h`, le même que KickSynth ; valeurs de composants supposées). Il est toujours actif,
sans réglage. Mesuré sur les kits d'usine : RMS −0,1 à 0 dB, crêtes ±0,5 dB, CPU +2,4 % au total (+8 %
sur le kit Init, très léger).

## Modulation (Krypt Rnge / Phs, LFO)

- **VALUES** : deux afficheurs Krypt, un pour SAMPLE (START PITCH SPEED GRAIN), un pour EFFECT (PAN
  CUTOFF SIZE SEND). Chacun montre un paramètre sur les 16 pads en 16 barres. Le cyan indique la
  valeur modulée du pad qui joue.
  - **DRW** : dessiner les valeurs. **RND** : les barres survolées prennent des valeurs aléatoires.
    **VAR** : glisser déplace les 16 valeurs ensemble, en gardant leurs écarts. Double-clic : valeur
    par défaut. Les numéros sous les barres sélectionnent le pad.
  - **RANGE** : jusqu'où la vélocité déplace le paramètre (100 % = toute la plage, centrée sur la
    valeur du pad). **PHASE** : sens de la courbe. À 0°, les coups forts montent ; à 180°, ils
    descendent ; à 90°, ce sont les vélocités moyennes qui vont le plus loin.
  - **VAL** / **MOD** : valeurs / ranges et phases aléatoires du côté (Krypt *Val* / *Mod*).
- **LFO 1 / LFO 2** : une destination parmi les 8 paramètres dynamiques. LEN de 1/16 à 16 mesures,
  calé sur la position du morceau (PHS = décalage). Formes sinus, triangle, scie, carré, S&H, aléatoire
  lissé. DEPTH. SPRD décale la phase d'un pad à l'autre.

## Samples

- Colonne de gauche : la base de samples (`samples/` par défaut, sous-dossiers compris). On y trouve
  recherche, durée, miniature et les pads qui utilisent chaque fichier. Choisir une ligne la charge
  dans le pad sélectionné ; une ligne peut aussi être glissée sur n'importe quel pad. `<` `>`
  parcourent la base. FOLDER change de dossier (mémorisé).
- Des fichiers glissés sur les pads se chargent à partir du pad visé (plusieurs fichiers = pads
  suivants). Un fichier glissé sur la forme d'onde va dans le pad sélectionné.
- Une nouvelle instance remplit ses 16 pads avec des samples courts (≤ 8 s) répartis sur toute la
  base. **RND KIT** (sous les pads) en tire 16 au hasard ; `<` `>` `RND` `CLEAR` au-dessus de la forme
  d'onde changent le sample du pad sélectionné. Les fichiers de plus de 64 s sont chargés sur leurs 64 premières secondes.
- Le chargement se fait en arrière-plan. L'ancien sample d'un pad n'est libéré qu'une fois que le
  thread audio est passé au nouveau.

## Kits (presets)

9 kits d'usine (réglages, les samples restent) : Init, Krypt Velocity, Slice Mangler, Granular
Drift, Freeze Stutter, Tape Kit, Velocity Morph, Reverse Space, LFO Scan. Les kits utilisateur
(`.kryptkit` : réglages dont START / END, 16 samples) sont dans `~/Library/Audio/Presets/RNODE/KryptSynth`.
SAVE AS / REPLACE / DEL, Program Change + Bank Select. L'état du projet DAW contient les 16 samples, le
dossier et le pad sélectionné.

## Écarts avec Krypt

- 16 pads joués par des notes au lieu de 6 voix, avec une sélection START → END, un mode et une
  boucle par pad.
- Pas de séquenceur, de générateur de patterns (Randomise / Filler), de Playlist ni de snapshots : le
  rythme vient du DAW, les sons des kits. Les Val / Mod de Krypt restent (VAL / MOD sur les afficheurs).

## Compilation

JUCE vient de `../evoPlugin/libs` (`-DKRYPT_LIBS=...`). Les Command Line Tools suffisent :

```
cmake -S . -B build -G "Unix Makefiles" -DCMAKE_BUILD_TYPE=Release
cmake --build build -j8
```

Le VST3 et l'AU sont copiés dans `~/Library/Audio/Plug-Ins`.

## Tests

| outil | vérifie |
|---|---|
| `build/krypt_test_artefacts/Release/krypt_test` | notes → pads (rappel du sample et des réglages), reconstruction granulaire exacte, pitch / speed / tape / reverse / freeze, slice calé sur le tempo, sélection START → END (zone jouée, coupure sans clic, reverse, glissement par la vélocité, slices), choke, mute / solo, range / phase de vélocité, LFO calé sur le morceau, reverb par pad, CPU, base de samples, remplacement des samples, kits, état DAW |
| `build/krypt_render_artefacts/Release/krypt_render <dossier> [s]` | rendu WAV des kits d'usine joués par des notes MIDI, niveaux, CPU |
| `build/krypt_hosttest_artefacts/Release/krypt_hosttest` | chargement du VST3 comme un hôte : paramètres, son, état, éditeur |
| `build/krypt_snapshot_artefacts/Release/krypt_snapshot out.png` | captures PNG de l'éditeur |
| `auval -v aumu Kry1 Rnod` | validation de l'AU |
