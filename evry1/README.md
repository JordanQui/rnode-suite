# EVRY-1 (RNODE)

Synthé VST3 / AU / Standalone qui rassemble le **pool de synthés MPE du studio SuperCollider**
(`~/Works/studio/modules/synths/`) : les SynthDefs sans interface du studio deviennent un seul
instrument, joué comme dans le studio par `~makeMpeVoice` (`modules/mpe_voice.scd`). Interface et
back-end RNODE (afficheur, presets, tranche, distorsion de l'Evolver, Analog Character, microtuning).

## État

| étape | contenu | état |
|---|---|---|
| 1 | les **61** synthés de `mpe_synths.scd` (kaivo, fbsine, oregonator, plaits, rings, analog, henon, bessel, juno, sh4d, mini) | fait |
| 2 | les **48** synthés Mutable Instruments de `mpe_mi_synths.scd` (plaits, braids, rings, elements, tides, omi) — `src/dsp/SynthsMi.cpp` | fait |
| 3 | les **22** synthés « Pi » de `mpe_piano_synths.scd` (niveau constant, vélocité = timbre, molette = second caractère) — `src/dsp/SynthsPi.cpp` | fait |

131 synthés au total, dans l'ordre du catalogue du studio (`mpe_window.scd`).

## Moteur

- **96 kHz, qualité maximale** : les voix tournent à 96 kHz en blocs de 128 échantillons, soit le
  même taux de contrôle que le serveur du studio (48 kHz / 64 = 750 Hz). Les arguments des SynthDefs
  sont lus une fois par bloc, les signaux de contrôle multipliés à un signal audio sont interpolés
  sur le bloc (BinaryOpUGen), les `Lag` tournent au taux de contrôle en float, `EnvGen.kr` donne un
  niveau par bloc. Les modules Mutable tournent aussi à 96 kHz (Braids à son taux natif, sans
  rééchantillonnage). La sortie est rééchantillonnée vers la fréquence de l'hôte (sinc Kaiser,
  contourné à 96 kHz).
- **Chaque synthé est le portage C++ de son SynthDef** (`src/dsp/Synths.cpp`), arithmétique de SC
  comprise : SuperCollider évalue les opérateurs **de gauche à droite sans priorité**
  (`Saw * 0.5 + Saw2 * 0.25 + Pulse * 0.25` = `((0.5 Saw + Saw2) × 0.25 + Pulse) × 0.25`), et le
  son du studio est celui-là.
- **UGens** (`src/dsp/ScUgens.h`) portés depuis les sources de SC 3.14 et des sc3-plugins :
  SinOsc, Saw / Pulse / Blip (noyau de Dirichlet intégré, comme SC), LFTri, VarSaw, SyncSaw,
  FBSineC, HenonL, Oregonator, BMoog (Blackrain, avec sa résonance en retard d'un bloc), Friction
  (MCLD), WaveletDaub (Daubechies D4), RLPF, LPF, Ringz, Klank, Pluck, CombC / CombL, DelayC,
  LeakDC, bruits blanc / brun / rose (générateur taus88 de SC), LFNoise1, Trig1, Impulse, Line,
  EnvGen (adsr, perc), Pan2 / XFade2 (table de sinus), SelectX, LocalIn / LocalOut (un bloc de
  retard), BPF, Dust, TRand, GrainFM.
- **Mutable Instruments** (`src/dsp/MiUgens.cpp`) : MiPlaits, MiRings (dont le « Disastrous
  Peace »), MiBraids (resamp 1 : 96 kHz puis libsamplerate `SRC_SINC_FASTEST`, copie dans
  `libs/libsamplerate` ; resamp 2 : décimation / bits / waveshaper), MiElements, MiTides, MiOmi,
  pilotés exactement comme leurs wrappers mi-UGens, sur la copie `libs/mi-eurorack` (gardes
  d'inclusion d'omi renommées `OMI_`, elles entraient en collision avec elements).

### Fidélité (mesurée)

`tools/sc_reference.py` fait rendre chaque SynthDef par SuperCollider lui-même (NRT, 96 kHz,
bloc 128 comme EVRY-1, ou `EVRY_SR=48000` pour le réglage du studio ; mêmes arguments), `tools/compare.py` compare au rendu C++ (`evry_render`) : niveau RMS,
enveloppe (trames de 50 ms), spectre en tiers d'octave, au-dessus de 20 Hz.

- note 60, pression 0,7, slide 0,4 : **52 synthés à moins de 0,5 dB** en niveau et en spectre ;
- note 48, pression 0,3, slide 0,9, molette 0,6 : même résultat.

Les écarts restants sont attendus : synthés excités par du bruit ou chaotiques (Rings Bow / Sym /
String, Klank Bow, Bessel Fdbk / Plate, Mini Drift, Oregon Moog, Friction) — niveau et spectre
justes, détail temporel différent ; Bessel Klank sature déjà dans SC (+4,7 dB RMS), ici limité par
l'étage de sortie ; Henon est muet dans SC à la plupart des réglages (l'itération diverge et se
fige), ici aussi.

À 96 kHz (SC réglé pareil), 94 des 131 synthés sont à moins de 0,5 dB en niveau et 1,5 dB en
spectre ; les autres sont les mêmes cas de bruit / chaos que ci-dessous. Bessel Klank sature dans SC
(+13,7 dB RMS) : son preset d'usine a la sortie réduite (3,2).

Étapes 2 et 3 (mesurées à 48 kHz, mêmes deux jeux d'expression) :

- Tides (8), Omi (8), Plaits (8), Braids Sub / Sync / Swarm / Harm / FBFM / Wtbl, Rings Intern /
  Peace, Elements Bow / Mallet / String / Bell, et 14 des 22 Pi : **à moins de 0,5 dB**.
- Plaits VA : l'aux de Plaits est muet dans SC quand `harmonics` vaut exactement 0,5 (ctrl1 au
  centre) ; ce défaut n'est **pas** reproduit, l'aux joue normalement (+3,7 dB par rapport au studio).
- Écarts de variance, vérifiés : Pi Grand / Bessel / Klank (marteau de bruit blanc dans des
  résonateurs étroits : SC lui-même varie de 8 à 12 dB d'un rendu à l'autre), Elements Blow /
  Strike / Hybrid / Strings et Rings FM (le bruit de l'excitateur Blow de Mutable : changer
  seulement la graine déplace le niveau de 3 à 4 dB, Blow est chaotique à faible pression dans SC
  comme ici), Pi MI Rings et Pi MI Elem (marteau de bruit, souffle Elements), Rings Sympa / String / Chord / Space, Pi Henon / Oregon / Mini (chaos).
- Restent à +2 dB sans explication trouvée : Braids Bow et Bell (modèles physiques, spectre juste).
- Omi Pluck / Metal et Pi Oregon donnent des NaN dans SC à certains réglages ; pas ici.

## Jeu

- **Auto** (par défaut) : le canal 1 est un clavier standard (polyphonique), les canaux 2 à 16 sont
  des canaux de notes MPE, en même temps. Dans Ableton Live, un plug-in hors mode MPE reçoit tout
  sur le canal 1 (bend et slide par note supprimés, pression en aftertouch polyphonique) : il joue
  alors en polyphonie ; en mode MPE chaque note a son canal et son expression. EVRY-1 se déclare
  compatible MPE : **en AU, Live le met en mode MPE tout seul**. En VST3, Live n'a aucun moyen de
  le savoir (seule une liste interne d'Ableton le permet) : il faut activer « Enable MPE Mode »
  dans le menu contextuel du plug-in, ou enregistrer ce réglage comme configuration par défaut.
- **MPE** (comme le studio) : une note par canal, une nouvelle note sur un canal relâche la
  précédente ; `amp` = vélocité puis pression, `mod` = CC74 (mémorisé par canal, la note démarre
  avec la position du doigt), bend par note ±48 demi-tons, canal 1 = canal maître (Bend Range).
  CC1 = `wheel` pour les synthés qui l'ont (bessel), sinon le slide. Après le note off la voix
  n'écoute plus (le reset d'expression du Seaboard ne coupe pas la release) ; le gate se ferme au
  moins 30 ms après le début (`minHold`).
- **Standard** (clavier non MPE) : polyphonique sur un canal, la vélocité donne la pression de
  départ (VEL > PRESS), aftertouch de canal ou polyphonique, CC74 / CC1 pour toutes les notes,
  bend = Bend Range.
- **Ctrl 1 / Ctrl 2** : les `ctrl1` / `ctrl2` des SynthDefs (résonance, ratio, sub, position...),
  remis au défaut du SynthDef quand on change de synthé, grisés quand le synthé les ignore.
  **Release** : facteur sur le `rls` du SynthDef. Courbes de pression et de slide, spread
  (`~mpeNotePanSpread`), 16 voix.
- **Tranche** (`\mpeStrip`) : EQ 4 bandes, chorus (0,23 / 0,27 Hz), Wide (copie retardée dans le side seulement, à la place du Haas), pan. **Back-end** :
  distorsion + gate de l'Evolver par voix, Analog Character (toujours à 100, sans potard), niveau, étage de
  sortie. Microtuning (Scala, MTS-ESP) comme les autres RNODE.
- **Ampli de ligne** (Analog Character, `src/dsp/LineAmp.h`) : étage à transistor modélisé comme un circuit
  (le même que KickSynth, valeurs supposées), à la place de l'ancienne EQ de sortie. OUTPUT est avant lui et
  règle donc aussi son attaque. Mesuré à Analog 100 sur les 141 sons reproductibles : niveau −2,4 à +1,2 dB
  (−0,35 en moyenne), CPU +0,8 %. Banc : `evry_warmbench cpu|hash|level`.
- All Sound Off (CC120) coupe tout (fondu de 4 ms), comme le panic du studio.

## Presets d'usine

`Init`, la série **herb_** (sons dans l'esprit des synthés de Herbie Hancock : basse ARP de
*Chameleon*, Clavinet de *Head Hunters*, Rhodes de *Mwandishi*, ARP 2600 et ring mod de *Sextant*,
cordes de *Butterfly*, PWM de *Hang Up Your Hang Ups*, lead de *Thrust*, stabs de *Rockit*,
vocodeur de *I Thought It Was You*, cloche FM de *Future Shock*, basse de *Spank-a-Lee*), puis
chaque synthé du pool tel que son SynthDef (« Famille - Synthé »).

## Outils

| cible | rôle |
|---|---|
| `evry_render <synth> <out.wav> [s] [note] amp= mod= wheel= hold=` | rendu hors ligne (sans coloration : analog 0, spread 0, gain 1) |
| `tools/sc_reference.py` | rendus de référence par SuperCollider (NRT) |
| `tools/compare.py` | comparaison C++ / SC |
| `evry_selftest` | presets, MPE, mode standard, états, 44,1 / 96 kHz |
| `evry_snapshot` | capture de l'interface |

Build : `cmake -S . -B build -DKICK_LIBS_DIR=../evoPlugin/libs && cmake --build build --target Evry1_VST3`.
