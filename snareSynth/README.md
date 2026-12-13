# SnareSynth (RNODE SNR-1)

Moteur de caisse claire VST3 / AU / Standalone, construit comme pearlSynth et evoPlugin (kit d'interface RNODE, distortion de l'Evolver, suréchantillonnage, presets, outils de test). Il reprend les snares de la boîte à rythmes **MDM1** (`studio/modules/drums.scd`) : les 15 SynthDefs de la piste Snare deviennent les modèles d'**un seul** instrument. On y joue la caisse comme une piste du MDM1 : profondeurs de vélocité, molette, aftertouch sur le VCA, hit spread, hauteur suivie depuis C3.

Le moteur est une caisse claire complète, de la baguette au timbre : changer de modèle de peau ou de timbre ne change que l'élément concerné.

```
BAGUETTE ─┬─ peau de frappe (HEAD MODEL) ──┬──────────── corps ──┐
(impulsion │      │ air                     │                    ├─ drive ─ VCA MDM1 ─ DIST ─ niveau ─ pan
 de contact)├─ peau de timbre ─ timbre (WIRES) ─────────── timbre ─┤   (gate, aftertouch)
           ├─ fût (SHELL), cercle (RIM)                          │
           └─ clic (SNAP), crack de la peau ─────────────────────┘
```

## Les modèles

**Peau (HEAD MODEL)**, les six moteurs de snare du MDM1. COLOR et TENSION changent de rôle selon le modèle (l'écran sous le sélecteur l'indique) :

| Modèle | D'après (MDM1) | Ce que c'est | COLOR | TENSION |
|---|---|---|---|---|
| 808 | `drum808Snare`, `drumBraidsSnare` | deux résonateurs en T ponté ; la hauteur monte avec l'amplitude (polarisation du transistor) puis redescend en décroissant | grave ↔ aigu | intervalle (1,4–2,0) |
| 909 | `drum909Snare` | deux VCO triangle à bande limitée (polyBLAMP, repris de pearlSynth), arrondis par un shaper, enveloppe de hauteur | niveau du VCO 2 | intervalle du VCO 2 |
| MI | `drumSnare`, `drumMiPlaitsSnare` | cinq résonateurs modaux aux rapports de la snare analogique de Plaits (1 / 2 / 3,18 / 4,16 / 5,62) | modes aigus | étirement |
| MODAL | `drumModoSnare`, `drumSnarePhys` | membrane : les 10 premiers modes de Bessel, chacun dédoublé par le couplage avec la peau de timbre (battement d'autant plus fort que les deux peaux sont accordées pareil), pondérés par la forme du mode au rayon de frappe (au centre : seulement les modes (0,n)), raideur de la peau | position de frappe (centre → bord) | raideur (inharmonicité, aigus plus courts) |
| FM | `drumMdEfmSd` | FM à deux opérateurs, indice qui décroît (EFM SD du MachineDrum) | indice | rapport (1–5) |
| RING | `drumSh4dSnare` | deux résonateurs, l'un module l'autre en anneau (sommes et différences) | quantité d'anneau | intervalle |

Les résonateurs sont des modes en forme complexe à un pôle : une impulsion d'aire 1 sonne avec une amplitude 1 quelle que soit la fréquence, et seul le spectre de la baguette décide de ce que chaque mode reçoit. Changer de fréquence fait tourner l'état sans toucher son amplitude, donc les bends ne produisent aucun glitch. Une nouvelle frappe excite à nouveau la même caisse sans la redémarrer : roulements et flams s'accumulent comme sur un vrai fût.

**Timbre (SNARES)** :

| Modèle | D'après (MDM1) | Ce que c'est |
|---|---|---|
| NOISE | snares TR | bruit blanc, passe-bande (TONE = centre, TENSION = largeur), sa propre enveloppe |
| WIRES | `drumModoSnare` | la peau de timbre (3 modes, accord **Reso Head**) est poussée par l'air de la frappe et par la peau de frappe. Les cordes suivent son amplitude tant qu'elle reste nettement au-dessus d'un seuil fixé par leur tension (sigmoïde sur le log du rapport), et elles claquent à chaque oscillation. Cordes tendues : il faut une plus grande amplitude et le claquement est plus net. Une frappe douce ne fait presque pas grésiller. Ensuite peigne, passe-haut, puis passe-bas (acier fin : rien au-dessus de 9–13 kHz) |
| SPRING | `drumSnareDelay` | bruit dans six lignes de retard courtes modulées par du bruit (ressorts) |

**Baguette (STICK)** : impulsion de contact en cosinus surélevé, de 6 ms (balai, mailloche : sombre) à 0,2 ms (pointe en bois : brillante, rugueuse). **SNAP** : clic de la baguette sur la peau. **RIM** : rimshot ; la baguette touche aussi le cercle métallique (3 modes), frappe plus fort et plus près du bord.

**INSIDE** : accord de la peau de timbre, sourdine (raccourcit tout, les harmoniques encore plus), résonance du fût en bois, étage transistor de sommation (de propre à saturé), dérive (les circuits dérivent avec la température et aucune frappe n'est identique : hauteur, decay, position de frappe, baguette).

Pour MODAL (et MI, moins fort), le **crack** de la peau : au-delà du dixième mode, les modes sont trop serrés pour être distingués. Ils sortent comme une bande de bruit frappée par la baguette, plus brillante avec une baguette dure, une peau tendue ou une frappe près du bord.

## Jeu MDM1

- **Vélocité**, avec la règle du MDM1 : à vélocité max, le paramètre est à la position du fader ; plus doux, il est décalé de −profondeur (bipolaire, ±100 % = toute la course). Vel > Stick (frappe douce = baguette plus douce, plus sombre), Vel > Bend (la peau se tend moins), Vel > Snappy. Vel > Level fixe la force de la frappe, donc aussi, via les seuils, la réponse du timbre : mesuré sur le son par défaut, une frappe à vélocité 0,3 baisse le corps de 9,8 dB et le timbre de 13,1 dB.
- **Molette** : une destination au choix (Muffle, Color, Snappy, Decay, Tune, Wire Tone, Stick, Drive), profondeur bipolaire.
- **Aftertouch** (canal, et polyphonique sur la note qui sonne) sur le VCA, comme `~drumGateEnv` : à droite, la frappe dure TOUCH HIT puis la pression tient le son (lissage de 10 ms en montée, 60 ms en descente, comme le MDM1). À gauche, la pression étouffe la caisse. Ici le choke est physique : c'est une main sur la peau qui amortit peaux, timbre et fût. Relâcher la pression ne fait pas revenir le son (mesuré : −16 dB avant, rien après).
- **Hit spread** : chaque frappe tombe à sa propre place aléatoire dans le champ stéréo (au centre : le niveau mono des deux côtés, comme `~drumOut`).
- **Haas** (tranche `\drumStrip` du MDM1, repris de kickSynth) : au-dessus du crossover (80 Hz .. 8 kHz) le côté droit est retardé (1 .. 40 ms, interpolation cubique), fondu à puissance constante avec le son sec ; les graves ne bougent pas. À 0 il est contourné (sortie identique, aucun coût).
- **Hauteur** : la caisse sonne à TUNE sur la note 60 (C3, la référence des snares du MDM1). +12 donne l'octave au-dessus (Key Track 100 %).
- **Note off** : *One Shot* (la caisse sonne jusqu'au bout) ou *Gate* (le note off relâche le VCA en RELEASE, comme les pistes du MDM1). **Flam** : une note de grâce à 45 % de la vélocité, 4 à 60 ms avant chaque frappe.

## Distortion de l'Evolver

Section **DIST > OUTPUT** : le même étage que dans evoPlugin et pearlSynth (`DistortionGate`), après le VCA et avant le niveau. Écrêteur tanh jusqu'à +40 dB, anti-repliement ADAA, noise gate intégré (maintien 25 ms, hystérésis, fermeture 10 ms) qui coupe la queue saturée. DIST 0 = court-circuité, 1 = gate seul. Mesuré sur un 808 long : facteur de crête 2,6 → 1,3 à 99, et à 60 la queue est coupée à 0,75 s au lieu de 1,05 s.

## Caractère analogique

Le synthé est **toujours pleinement analogique** : *Analog Character* fixé à 100 (usé), sans potard ni paramètre d'automation ; une autre valeur dans un ancien preset est ignorée. Le moteur garde l'échelle pour les mesures (0 = circuit idéal, 50 = nominal). Il reprend l'*Analog Character* d'evoPlugin : tolérances, jitter de la hauteur, VCA OTA, étage d'entrée de l'A/D devant la distortion. S'y ajoute l'**ampli de ligne de la voix** (`src/dsp/LineAmp.h`, le même circuit que dans KickSynth) : un étage discret à émetteur commun en classe A, couplé en alternatif, entre la distortion et le niveau. Il ne s'agit pas d'un effet, c'est un circuit modélisé :

- non-linéarité du transistor : courbure re = VT/Ie (H2 à bas niveau), blocage exponentiel d'un côté et saturation Vce de l'autre ;
- mémoire : le condensateur d'entrée se charge par le courant de base et, en saturation, par la jonction base-collecteur. Après une frappe forte, la polarisation a glissé : le roulement ou le flam qui suit trouve l'étage là où le coup précédent l'a laissé, et il récupère par Rb·Cin (47 ms) ;
- multirate : la part non linéaire de la charge est intégrée par blocs de 16 échantillons, la part linéaire (passe-haut de couplage) à chaque échantillon. Mesures identiques à la version échantillon par échantillon, aliasing −107 dB en 2x, coût divisé par 5.

L'ancienne EQ de sortie d'evoPlugin (+0,6 dB vers 90 Hz, −1 dB au-dessus de 14 kHz) est retirée, car aucun circuit ne la justifiait. Mesuré sur les sons d'usine à Analog 100, niveau égalisé, par rapport à la version précédente : −0,3 à −0,8 dB sous 100 Hz, +0,5 à +1,3 dB au-dessus de 8 kHz. Le niveau reste à 0,4 dB de l'idéal. CPU (motif en doubles-croches, 4x, `snr_warmbench cpu`) : −0,3 à −6 % selon le son, −2,5 % au total, le circuit compris. Les gains de panoramique ne sont plus recalculés tant que la position ne bouge pas. L'étage transistor de sommation (DRIVE) reste celui du moteur.

## Moteur

Suréchantillonné 1x / 2x / 4x (décimateurs halfband d'evoPlugin, en stéréo). Toute la sortie tourne au taux suréchantillonné : distortion, niveau, position stéréo, Haas, coupure DC et ampli de sortie (coude doux au-dessus de −2 dBFS). Coût en 4x : environ 1 % d'un cœur en jouant sans arrêt, 1,5 % dans le pire cas (MODAL + SPRING + rim + fût, decays au maximum). La voix se met en veille dès que tout s'est éteint.

## Sons d'usine

Init (MODAL + WIRES, caisse en bois), 808 Snare, 909 Snare, MI Snare, Modo Snare, EFM Snare, SH-4d Snare, Spring Snare, Rimshot, Piccolo, Fat Funk, Brushes, Marching (avec flam), Dead Tom Snare, Trap Snap (hit spread), Laser Snare, Gated Snare (distortion de l'Evolver), Pressure Snare (aftertouch : sans pression c'est une caisse courte, avec pression elle tient).

Presets utilisateur : `~/Library/Audio/Presets/RNODE/SnareSynth/*.snrpreset`. Program Change + Bank Select (CC0) : index = banque × 128 + programme.

## Build

Les librairies (JUCE, eurorack/stmlib) sont celles d'evoPlugin : un dossier `libs/` local est utilisé s'il existe, sinon `../evoPlugin/libs` (ou `-DSNARE_LIBS_DIR=...`). stmlib n'est utilisé qu'en en-têtes (polyBLAMP).

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j8
./build/snr_selftest_artefacts/Release/snr_selftest     # presets, MIDI, modèles, jeu MDM1, distortion, ampli de ligne
./build/snr_warmbench cpu | hash <analog> | raw <son> <fichier> <analog>   # CPU, sommes de contrôle bit à bit, rendus A/B
./build/snr_hosttest_artefacts/Release/snr_hosttest     # charge le VST3 comme un hôte
./build/snr_render 0 snare.wav 1.5 60                   # rendu WAV d'un son d'usine (+ % CPU)
NOTES="0:60:1,0.25:60:0.4" ./build/snr_render 4 v.wav 1 # motif de notes : temps:note:vélocité
TOUCH="0.1:1" ./build/snr_render 17 at.wav 1            # aftertouch (WHEEL=... pour la molette)
./build/snr_snapshot_artefacts/Release/snr_snapshot ui.png 0
auval -v aumu Snr1 Rnod                                 # validation AU
```

Pas repris de pearlSynth : l'accordage microtonal (Scala, MTS-ESP), peu utile pour une caisse claire.
