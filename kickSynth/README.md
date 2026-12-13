# KickSynth (RNODE KCK-1)

La piste **Kick** de la boîte à rythmes **MDM1** (studio, `modules/drums.scd` + `drums_ui.scd`) devient un plugin VST3 / AU / Standalone. On y retrouve ses 13 moteurs dans un menu déroulant et tout ce qui entoure une frappe dans la MDM1 : profondeurs de vélocité et de molette sur chaque fader, aftertouch sur le VCA, hauteur jouée par la note, spread, tranche de la table de mixage. L'interface est celle de RNODE (PRL-1, evoPlugin). Le back end est celui de nos synthés : la distortion de l'Evolver avec son gate, le microtuning et le suréchantillonnage.

## Les 13 moteurs (menu ENGINE)

Ce sont les moteurs de `~drumSynthOptions[0]`, dans l'ordre du menu de la MDM1 (les boutons `<` `>` le suivent). Le menu les range par famille. Chaque moteur est le portage C++ de son SynthDef, avec les mêmes faders, plages, warps (lin / exp), valeurs par défaut et hauteur de référence que `~drumSynthCatalog`.

| Moteur | Modèle | Faders |
|---|---|---|
| MI Kick | sinus, sweep exponentiel, FM qui suit le sweep et dure plus longtemps, click de bruit filtré passe-bande / HP / LP | Decay, FM, Click, Clk Atk, Clk Dec, Drive, Pitch Amt, Pitch Dec, Clk HP, Clk LP |
| Membrane | modes de membrane circulaire (ratios de Bessel, Ringz), raideur, pertes, couche de sweep sur un sinus | Decay, Tension, Loss, Click, Clk Atk, Clk Dec, Pitch Amt, Pitch Dec |
| FM Kick | porteuse sinus, FM décroissante | Decay, Ratio, FM Amt, FM Dec, Click, Clk Atk, Clk Dec, Drive |
| Plaits BD | **le code de Mutable Plaits** (analog bass drum, moteur 13, avec le mapping HARMONICS de `BassDrumEngine`, l'overdrive et l'étage de sortie de la voix) + la chute de hauteur de la MDM1 | Harm, Timbre, Morph, Decay, Pitch Amt, Pitch Dec |
| 606 / 707 / 808 / 909 BD | les 4 kicks TR de la MDM1 | ceux de la MDM1 (Sweep, Tone, Attack…) |
| Phys BD | modèle physique : peau balayée, contact de la batte (feutre ↔ bois), modes de peau, fût | Decay, Tension, Beater, Shell, Position, Pitch Amt, Pitch Dec |
| SH4d BD | style Roland SH-4d : sous-oscillateur, FM d'attaque, click | Decay, Sub, Attack, Clk Atk, Clk Dec, Pitch Amt, Pitch Dec, Punch |
| MD EFM BD | Elektron MachineDrum EFM : porteuse fixe, c'est l'indice de FM qui balaie | Decay, Ratio, FM Amt, FM Dec |
| Braids BD | **le code de Mutable Braids** (KICK, modèle 34) en virgule fixe, avec les tables du module, à 96 kHz comme sur le module, puis son étage lo-fi | Decay (timbre), Tone (color), Release, Decim, Bits, Shape |
| Modo BD | kit acoustique MODO : peau de frappe et peau avant percée couplées (dédoublement des modes), fût, coussin, batte, position, souffle de l'évent | Decay, Reso, Muffle, Shell, Beater, Position, Pitch Amt, Pitch Dec |

Les UGens SuperCollider utilisés (SinOsc, `Env.perc` / `Env.asr` avec leurs courbes, BPF / LPF / HPF, Ringz, WhiteNoise, BrownNoise, `Impulse.ar(0)`, LagUD) sont portés depuis les sources de SC (`src/dsp/Ugens.h`). Le moteur tourne suréchantillonné, mais une frappe sonne comme à 48 kHz, le taux du studio. Les bruits gardent leur niveau par Hz, et les constantes par échantillon de Plaits (impulsions, pôles, Q du résonateur) sont recalculées pour le taux du moteur.

Choisir un moteur dans le menu remet ses faders à leurs valeurs par défaut de la MDM1 et les profondeurs vel / molette à 0, comme `~switchDrumSynth`. Si l'hôte automatise le paramètre Engine, les faders gardent leur position.

## Ce qui vient de la MDM1

- **Faders = position 0..1** (comme les sliders de la MDM1). Leur valeur et leur unité dépendent du moteur. Double-clic : valeur par défaut de la MDM1.
- **VEL / MW sous chaque fader** (`~drumModulatedParams`, `~modApply`) : profondeurs bipolaires où ±1 vaut une course complète du fader. À vélocité 127, le son est celui du fader. Une frappe plus douce le décale. La molette (CC1) le déplace aussi sur la frappe qui sonne encore.
- **Aftertouch → VCA** (`~drumGateEnv`) : AT > VCA à droite, la frappe dure AT HIT puis la pression tient le son sous le doigt, quel que soit le moteur. À gauche, la pression l'étouffe. Fonctionne avec la pression canal et la pression polyphonique (sur la note de la frappe en cours).
- **Enveloppe gate** `Env.asr(0, 1, decay)` avec la courbe de chaque moteur, fin de vie `Line.kr(life + decay)` et maintien de 2 s maximum.
- **Hauteur par la note** : C1 (36) joue la hauteur de référence du moteur, +12 = une octave (`~drumPitchForNote`).
- **Une nouvelle frappe ferme le gate de la précédente**, qui finit sa release : les queues se superposent comme dans le studio. 8 frappes sonnent au plus, la plus ancienne s'efface en 3 ms.
- **Tranche** (`\drumStrip`) : Spread (position aléatoire tirée à chaque frappe), Pan (translation du champ stéréo), EQ 4 bandes `BLowShelf` / `BPeakEQ` / `BPeakEQ` / `BHiShelf` avec les plages de la table de mixage. L'EQ se règle sur la courbe (glisser = fréquence / gain, molette = Q, double-clic = 0 dB) ou avec les potards.

## Distortion de l'Evolver, accordage

- Section **DIST > OUTPUT** : le même étage que dans evoPlugin et PRL-1 (`DistortionGate`). Drive tanh jusqu'à +40 dB avec ADAA, gain de compensation 0,8, et noise gate (ouverture à −48 dB, fermeture à −54 dB, maintien 25 ms). Il agit sur chaque frappe après son VCA, comme sur les voix de l'Evolver, et avant la tranche et le niveau. 0 = court-circuité (identique à l'échantillon près), 1 = gate seul.
- **Tuning** : 12-TET, tempéraments historiques, maqam, gamelan, EDO, Bohlen-Pierce, fichiers Scala (.scl / .kbm), MTS-ESP et SysEx MIDI Tuning Standard. La table d'accordage pilote la note de chaque frappe.

## Caractère analogique (evoPlugin)

- Le synthé est **toujours pleinement analogique** : le même *Analog Character* que dans evoPlugin (`src/dsp/Analog.h`), fixé à 100 (usé), sans potard ni paramètre d'automation. Une autre valeur dans un ancien preset est ignorée. Le moteur garde l'échelle pour les mesures (`kck_warmbench`, `kck_selftest`) : 50 = nominal. 0 = circuit idéal, c'est-à-dire la MDM1 à l'échantillon près.
- **Tolérances par voix** : chaque voix du pool a ses composants (accord ±2,5 cents, temps ±4 %, fréquences des faders ±2 %, gain ±3 % à 50). Deux frappes successives ne sont donc jamais tout à fait identiques.
- **Jitter VCO** sur la hauteur (≈ 0,4 + 0,2 cent rms), **VCA OTA** (tanh décalé : compresse les crêtes des frappes fortes, un peu d'harmonique 2), **étage d'entrée de l'A/D** devant la distortion de l'Evolver (genou doux à 0,7, seulement quand la distortion est active).
- **Ampli de ligne de la piste** (`src/dsp/LineAmp.h`) : le circuit de réchauffement. Les moteurs sont des SynthDefs et ne modélisent aucun circuit. On modélise donc celui qui, dans une boîte à rythmes analogique, porte la somme des frappes jusqu'à la console : un étage à émetteur commun en classe A, couplé en alternatif, placé avant la tranche. Ce n'est pas un effet, c'est le circuit :
  - non-linéarité du transistor : courbure re = VT/Ie (H2 à bas niveau), blocage exponentiel d'un côté et saturation Vce de l'autre (limites asymétriques, 1 et 2,23 Iq) ;
  - mémoire : le condensateur d'entrée se charge par le courant de base et, en saturation, par la jonction base-collecteur. La polarisation glisse, comprime les cycles suivants et revient par Rb·Cin (47 ms) ;
  - un circuit par côté qui porte la **somme** des frappes : intermodulation et mémoire d'une frappe à la suivante. Une frappe centrée reste mono (le côté droit est alors calculé une seule fois).
  - Valeurs de composants : hypothèse de modélisation, puisqu'aucun schéma n'existe pour une SynthDef (Iq 1 mA, Re 1 k, Rc 4,3 k, 12 V, β 200, Cin 1 µF, Rb 47 k, Rs 1 k).
  - Laissés de côté, ordres de grandeur à l'appui (`kck_warmbench stage`) : l'échauffement (la classe A dissipe *moins* avec le signal : −0,5 K, +0,009 dB), l'affaissement de l'alimentation (courant quasi constant en classe A) et le pôle Miller (> 300 kHz).
- L'ancienne **EQ de sortie** d'evoPlugin (+0,6 dB vers 90 Hz, −1 dB au-dessus de 14 kHz, doublés à 100) est retirée : aucun circuit de la chaîne ne la justifiait. Conséquence mesurée : à 100, les frappes sont 0,3 à 1,4 dB sous leur ancien niveau, et la balance graves / aigus n'est plus teintée.
- Non repris d'evo : le ladder non linéaire et le mixeur saturant. Les moteurs de kick n'ont pas ces étages.

### Mesures (`kck_warmbench`)

| | Analog 50 | Analog 100 |
|---|---|---|
| H2 / H3, sinus à 0,8 | −50,8 / −77 dB | −43,6 / −61 dB |
| THD à 0,8 / 1,4 | 0,29 % / 0,55 % | 0,67 % / 5,0 % |
| IMD (60 Hz + 3 kHz, corps 0,8) | 0,84 % | 2,3 % |
| Après 150 ms saturé : gain, H2 d'une sonde 1 kHz à +2 ms | −0,20 dB, −39 dB | −0,37 dB, −35 dB |
| Retour (gain à 0,01 dB près ; H2 de la sonde au repos) | 100 à 200 ms ; −75 dB | 100 à 200 ms ; −69 dB |

Aliasing résiduel (sinus 7 kHz à 1,0, Analog 100) : −58 dB en 1x, −107 dB en 2x, −113 dB en 4x. Le circuit est **multirate** : la part linéaire de la charge de Cin (couplage et part linéaire du courant de base, un seul pôle) est calculée à chaque échantillon. La part non linéaire, qui varie lentement (≥ 1 ms), est intégrée par blocs de 16 échantillons et suit en rampe la pente du bloc précédent. Les mesures ci-dessus sont identiques à 0,1 dB près à la version échantillon par échantillon, pour un coût 5 fois plus faible (0,11 % d'un cœur en 4x). CPU, motif dense en doubles-croches avec 8 frappes qui se chevauchent, Analog 100 : −10 à −24 % selon le moteur par rapport à la version précédente (−15 % au total). Les caches d'exponentielles (enveloppes EnvGen, LagUD) donnent des valeurs identiques à l'échantillon près. Analog 0 reste identique à l'échantillon près aux 34 sons d'usine d'avant.

## Calcul en 64 bits

Tout le moteur calcule en flottant 64 bits (`kck::real`, `src/dsp/Real.h`) : oscillateurs, enveloppes, filtres, résonateurs, Plaits BD, distortion, tranche, suréchantillonnage et décimateurs, ainsi que la table d'accordage. Le plugin annonce le traitement double précision : un hôte 64 bits reçoit le signal tel quel, un hôte 32 bits le reçoit arrondi à la toute fin. Seul Braids reste dans ses entiers 16 bits d'origine, qui font partie de son son. `kck_render32` est le même rendu en 32 bits (`KCK_FLOAT32=1`). Avec `RAW=1`, on compare les deux sorties : la dérive de phase des sweeps et des résonateurs en 32 bits donne un écart de −36 à −100 dB sous la crête selon le son.

## Ajouts liés au clavier et à l'écran

Tune (±24 demi-tons autour de la hauteur MDM1), Key Track (100 % = la MDM1, 0 % = hauteur fixe), Bend, **Note Off** (*Gate* = comme la MDM1, la touche tient le corps du son ; *One Shot* = la release part dès la frappe), Vel > Amp (100 % = la MDM1). L'écran **ENGINE** montre la dernière frappe : son enveloppe (rose), la trajectoire de la fréquence du moteur, c'est-à-dire le sweep (cyan), et sa durée jusqu'à −40 dB.

## Build

Les librairies (JUCE, Mutable Instruments eurorack, madronalib) sont celles d'evoPlugin. Un dossier `libs/` local est utilisé s'il existe, sinon `../evoPlugin/libs` (ou `-DKICK_LIBS_DIR=...`).

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j8
./build/kck_selftest_artefacts/Release/kck_selftest       # moteurs, hauteurs, vel / molette / aftertouch, presets, état, distortion
./build/kck_render 8 808.wav 2 36                         # rendu WAV d'un son d'usine (+ % CPU, crête)
./build/kck_snapshot_artefacts/Release/kck_snapshot ui.png 7   # capture de l'interface
./build/kck_warmbench stage                               # mesures de l'ampli de ligne (harmoniques, IMD, mémoire, aliasing)
./build/kck_warmbench cpu 8 5                             # CPU par moteur, Analog 0 / 100 (moyenne et pire bloc)
```

Le plugin est validé par `auval -v aumu Kck1 Rnod`. Une frappe coûte environ 1 à 2 % d'un cœur en 4x.

Presets utilisateur : `~/Library/Audio/Presets/RNODE/KickSynth/*.kckpreset`. Les 36 sons d'usine sont intégrés en lecture seule : Init, un par moteur à ses réglages MDM1, puis des sons travaillés (Velocity 909, Wheel Sweep, Touch Boom, Gabber 909, Braids Lo-Fi, Modo Jazz Kick…).

## Choix et limites

- **Braids** : le source de MiBraids n'a pas pu être consulté. L'étage lo-fi suit donc le firmware de Braids (masques de bits, `SignatureWaveshaper`). Decim compte en échantillons à 48 kHz, comme au studio. Shape mélange le waveshaper à pleine échelle.
- **Plaits** : accent de 0,8 (valeur sans entrée LEVEL). Le fader *LPG* de la MDM1 n'est pas repris : sur les moteurs de batterie, Plaits court-circuite son LPG et ce fader n'avait donc aucun effet.
- Les **envois de reverb** de la tranche MDM1 ne sont pas repris : les reverbs sont dans la table de mixage du studio. Dans un DAW, ce sont des envois.
- Les écarts de niveau entre moteurs sont ceux de la MDM1 (606 BD plus doux, Modo et Phys plus forts).
