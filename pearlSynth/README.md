# PearlSynth (RNODE PRL-1)

Modélisation de circuit d'**une voie** de la boîte à rythmes Pearl Syncussion SY-1 (1979), assignée au clavier (mono, dernière note jouée, chaque touche frappe le tambour). Plugin VST3 / AU / Standalone, interface RNODE.

## Ce qui est modélisé

| Circuit | Modèle |
|---|---|
| VCO 1 / 2 | intégrateur à courant commuté + comparateur en inverseurs CMOS 4069, intégré exactement, coins anti-aliasés en polyBLAMP (stmlib). Défaut de bias du 4069 (moitiés inégales, harmoniques paires) réglable : **CMOS Bias** (25 % = le hardware) |
| CD4069UB | modèle au niveau transistor de l'inverseur monté en ampli (MOSFET N et P non appariés, loi quadratique avec transitions douces faible / forte inversion et triode / saturation, modulation de longueur de canal, Rf / Rin / charge, auto-polarisé à son seuil). Gain en boucle ouverte ≈ 18, coude asymétrique. Résolu une fois (bissection, double) puis tabulé (valeur + pente, Hermite) : tampons de sortie des VCO et tampons des étages du VCF |
| Convertisseurs expo | V/oct imparfait (différent sur les 2 VCO, le ratio FM bouge sur le clavier), résistance d'émetteur (Ic·re résolu exactement par Lambert W : aigus bas, excursions de FM montantes écrasées), retard du comparateur, Vt = kT/q qui suit la température ambiante et celle de chaque jonction (l'octave elle-même dérive, plus loin du Do4), dérives d'offset (générateurs lissés de Plaits), petite variation à chaque frappe |
| Alimentation | le courant de charge d'EG2 fait chuter le rail 9 V quelques ms : les seuils CMOS suivent, les VCO montent de quelques cents pendant l'attaque (petit « chirp ») |
| OSC MODE A–F | A : VCO 1 · B : FM VCO 1 → VCO 2 · C : VCO 1 + VCO 2 · D : C + balayage de hauteur par EG2 (force de frappe) · E : FM → VCO 2 en pseudo-dent de scie (montée forcée, ~2× la fréquence), VCF plus ouvert · F : bruit seul |
| VCF | deux pôles OTA en cascade (paires de transistors + tampons 4069), condensateurs 2n2 / 1n et résistances de CV 100k / 47k : P2 ≈ 4× P1 et bouge 2,13× plus vite → **écartement des pôles**. Pas de résonance d'origine (mod **Res**). Résolu comme dans un simulateur de circuit, comme les filtres d'evoPlugin : intégration trapézoïdale avec fréquences pré-déformées, équations non linéaires de toute la boucle (2 étages, 2 tampons 4069, rétroaction) résolues par Newton à chaque échantillon, en double, sans retard d'un échantillon (≈ 2,2 itérations par échantillon) |
| EG2 | one-shot qui charge le condensateur (attaque rapide qui claque, niveau = vélocité), décharge exponentielle, plus courte quand TUNE monte. DECAY = 6 ms – 2,6 s jusqu'à −40 dB en sortie, frappe pleine |
| EG1 (sweep) | décharge RC indépendante de la vélocité, UP / OFF / DOWN, jusqu'à 4,5 octaves |
| LFO / S&H | 0,4–50 Hz, carré / triangle CMOS ; S&H cadencé par le LFO (même LFO coupé), échantillonne le bruit ; retard RC du CV sur les VCO |
| Bruit | bruit blanc madronalib, passe-haut / passe-bas (bruit « doux ») |
| VCA | paire différentielle ; le courant de queue vient d'EG2 à travers un transistor source de courant : seuil doux à un Vbe (softplus). La fin de chaque decay est coupée et une frappe douce est plus courte (−40 dB : 0,75 s à pleine frappe, 0,46 s à vélocité 0,3 pour DECAY 6). Fuite de CV (« thump ») |

## Distortion de l'Evolver

Section **DIST > OUTPUT** : le même étage que dans evoPlugin (`DistortionGate`), placé au même endroit que sur l'Evolver, entre le VCA et le volume. Le fader LEVEL reste donc un volume et ne pousse pas la distortion.

- Écrêteur tanh, drive de 0 à +40 dB (`10^(DIST/50)`), gain de compensation de 0,8, anti-aliasing par antidérivée du premier ordre (ADAA).
- Noise gate intégré, déclenché par l'entrée : détecteur de crête avec maintien de 25 ms et retombée de 30 ms, hystérésis (ouverture à −48 dB, fermeture à −54 dB), ouverture en 0,5 ms et fermeture en 10 ms. Il coupe net la queue amplifiée, comme sur l'Evolver.
- Réglages : DIST 0 = court-circuité (les sons sans distortion sont identiques à l'échantillon près), 1 = gate seul, de 2 à 99 = drive + gate.
- Tourne au taux suréchantillonné. Mesuré sur le mode A à 1760 Hz avec DIST 99 : le repliement audible est à −88 dB en 4x (plancher de mesure), −59 dB en 2x et −33 dB en 1x.
- Coût : ≈ +0,25 % d'un cœur en 4x.
- L'écran affiche la courbe de transfert au drive courant, le niveau d'entrée en direct et la LED du gate.

Sons d'usine qui l'utilisent : **Dirty Tom** et **Gated Noise**.

## Moteur

Le moteur tourne suréchantillonné (1x / 2x / 4x, décimateurs halfband repris d'evoPlugin). Toute la sortie tourne aussi au taux suréchantillonné : distortion, niveau, coupure DC et ampli de sortie (coude doux au-dessus de −2 dBFS). Ses non-linéarités sont ainsi décimées avec le reste au lieu de se replier. Coût : ≈ 3,6 % d'un cœur en 4x en jouant sans arrêt (+0,25 % avec la distortion).

## Ajouts liés au clavier

Key Track, Glide, Env Trigger/Gate, Bend, Mod wheel → LFO, LFO Sync, accordages (Scala, MTS-ESP, tempéraments). La section **INSIDE** regroupe les trimmers et mods classiques : Osc2 Offset, FM Depth, CMOS Bias, Pole Spread, Res, VCF Drive, Drift, Vintage Track, Noise > VCA (caisse claire avec une seule voie), S&H Level, Vel Sens, Osc Reset.

## Build

Les librairies (JUCE, Mutable Instruments eurorack, madronalib) sont celles d'evoPlugin : un dossier `libs/` local est utilisé s'il existe, sinon `../evoPlugin/libs` (ou `-DPEARL_LIBS_DIR=...`).

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j8
./build/prl_selftest_artefacts/Release/prl_selftest        # presets, MIDI, modes, état, modèles analogiques, distortion
./build/prl_render 1 tom.wav 2 60                         # rendu WAV d'un son d'usine (+ % CPU)
./build/prl_snapshot_artefacts/Release/prl_snapshot ui.png # capture de l'interface
```

Presets utilisateur : `~/Library/Audio/Presets/RNODE/PearlSynth/*.prlpreset` (les 18 sons d'usine sont intégrés, en lecture seule).

Références : manuel du SY-4X (Aly James Lab, rétro-ingénierie du SY-1), guide du Behringer Syncussion SY-1.
