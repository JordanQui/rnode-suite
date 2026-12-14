# common/dsp : briques partagées de la suite

Des en-têtes sans dépendance (C++17, ni JUCE ni madronalib). Chaque synthé garde son identité : on ne partage ici que ce qui doit être **exactement** pareil partout.

| Fichier | Contenu |
|---|---|
| `Halfband.h` | décimateur et interpolateur demi-bande polyphasés, cascade `Decimator`, facteur de suréchantillonnage plafonné, latence à déclarer, découpe des blocs de contrôle aux événements MIDI |
| `SincReader.h` | lecture d'un échantillon à une position fractionnaire (sinus cardinal fenêtré, 12 points) |
| `Wide.h` | largeur stéréo à un réglage, façon Orban : son sec intact au centre, copie retardée (7 ms puis un passe-tout, coupée sous 300 Hz) dans le side seulement ; L + R = le son sec. Hihat, Snare, Tom, EVRY-1, Evo |
| `Svf.h` | filtre à variable d'état dont l'amortissement croît avec le niveau |

Tests : `c++ -std=c++20 -O3 common/tests/halfband_test.cpp -o /tmp/t && /tmp/t`, pareil avec `wide_test.cpp`

# Journal de la passe qualité DSP (décembre 2026)

Point de départ : tag `dsp-baseline`. Banc de mesure : `dspLab/` (il charge les VST3 eux-mêmes). Aucune comparaison avec Diva, Repro ou Kaivo n'a été faite : rien ici ne prétend les égaler.

## Corrections communes

### 1. Latence non déclarée
- **Défaut** : douze synthés annonçaient 0 échantillon alors que leurs filtres de décimation retardent le son de 23 à 46 échantillons (0,5 à 1 ms). Deux pistes censées tomber ensemble ne tombaient pas ensemble, et un layer passait en filtre en peigne.
- **Solution** : latence calculée depuis la chaîne réelle (`oversamplingLatency`) et redéclarée quand « Oversampling » change. La mesure tombe sur la valeur annoncée (Kick : 26 annoncés, 26 mesurés).
- **Compatibilité** : l'hôte compense désormais. Un projet où la piste avait été décalée à la main est à recaler d'autant.

### 2. Cadence interne sans plafond
- **Défaut** : « 4x » multipliait la cadence de l'hôte. À 192 kHz les moteurs tournaient à 768 kHz : quatre fois le calcul, et un autre son là où un modèle dépend de la cadence (Membrane Tom Kick +4,9 dB, E340 Rail +4,6 dB).
- **Solution** : un réglage désigne une cadence (4x = 176 ou 192 kHz), pas un facteur. À 44,1 et 48 kHz rien ne change.
- **Mesure** : écarts de niveau et de spectre entre 44,1 et 192 kHz ≤ 0,3 dB sur presque tous les programmes mesurés (Snare « Trap Snap » : 1,3 dB).

### 3. Douze copies du même décimateur
- **Solution** : une version polyphasée en mémoire contiguë. Même réponse à 10⁻¹⁵ près, 4 à 5 fois plus rapide ; Kick −5 à −19 % d'instructions, EMS −10 %.

### 4. Notes calées sur une grille
- **Défaut** : Evo, MetaSynth et EVRY-1 calculent par blocs de contrôle ; une note jouée au milieu d'un bloc attendait le suivant (jusqu'à 1,3 ms de flottement).
- **Solution** : Evo et Meta coupent le bloc à l'événement. EVRY-1 garde les blocs de scsynth mais retarde chaque voix de sa position dans le bloc : latence constante, déclarée.
- **Mesure** : flottement Evo 0,65 → 0,06 ms, EVRY-1 1,27 → 0,02 ms. MetaSynth garde environ 0,8 ms, qui viennent de la phase libre de ses oscillateurs.
- **Limite** : les note-off d'EVRY-1 restent sur la grille des blocs.

### 5. Coups muets sur les notes de durée nulle
- **Défaut** : un pad envoie note-on et note-off au même instant ; l'enveloppe était relâchée avant d'être montée. Silence sur Tom (116 programmes sur 128), Hihat (107 sur 126), E340 (81 sur 127), Snare en mode Gate. Le mode « One Shot » du Tom était muet pour la même raison.
- **Solution** : porte ouverte au moins 2 ms (Tom : l'attaque de 1 ms se termine avant la retombée).

### 6. Filtres qui saturent leur mémoire à chaque échantillon (Krypt, Granu, Meta, PPG)
- **Défaut** : `s1 = 2·tanh(s1/2)` appliqué à l'état est une fuite *par échantillon*. Sa force double avec la cadence et, rapportée au mouvement du filtre, augmente quand la coupure descend : la résonance à 100 Hz sortait 5 dB plus bas qu'à 1 kHz, avec plus de distorsion dans le grave.
- **Solution** : amortissement `k + c·bp²` dans la boucle à retard nul. `c` est calé pour reproduire l'ancien comportement à 1 kHz.
- **Mesure** : passe-bande à 100 Hz, distorsion −23,6 → −34,6 dB ; même réponse à 100 Hz, 1 kHz et 5 kHz.
- **Compatibilité** : un preset très résonant et coupé bas sonne plus fort (jusqu'à 5 dB à la résonance) et plus propre.

## Corrections par instrument

### Evo : enveloppes
Loi de décroissance mesurée sur l'enregistrement d'un vrai Evolver (`dspLab/evo_envelope.py`). Meilleur ajustement du moteur : hauteur 0,031 → 0,006 octave d'écart, niveau 0,72 → 0,18 dB. L'attaque et les temps du manuel restent des estimations.

### EMS (Sinthi) : ampli de sortie
Voir `emsSynth/docs/03-modeles-temps-reel.md`. L'écrêtage statique est remplacé par le circuit (C19, Q15, 741). Erreur d'onde en surcharge −13 à −35 dB face à ngspice, contre −1 à −19 dB.

### Tom : deux moteurs inaccessibles
Le paramètre Engine s'arrêtait à 12 pour 15 moteurs : Braids Tom et Modo Tom jouaient Plaits. **Incompatible** pour une automation du paramètre Engine (l'échelle normalisée change) ; les presets et projets stockent la valeur réelle et restent justes.

### MetaSynth : bruit blanc
Il perdait 3 dB dans la bande audible à chaque doublement de cadence. Le niveau suit maintenant la racine de la cadence ; inchangé au réglage par défaut.

### Granu, Krypt : lecture des échantillons
- **Défaut** : polynôme d'Hermite à 4 points. Sur une note transposée, les images montent à −33 dB pour un aigu de 8 kHz et −22 dB pour 12 kHz.
- **Solution** : `SincReader` (−73 et −69 dB), et cinq octaves de pyramide au lieu de deux.
- **Coût** : environ 2 ns de plus par lecture.
- **Vérification** (`lab.py`, même échantillon de test, avant/après) : Granu identique à 0,03 dB près à 48 kHz ; sur les notes aiguës la bande la plus parasitée baisse de 20 à 46 dB ; 2 à 25 % d'instructions en moins sur une note seule. Krypt : 128 programmes sur 128 sonnent, niveau inchangé.

### Réverbérations de Meta, PPG, Granu, Krypt (et Resochord de Meta)
- **Défaut** : le pôle d'amortissement était un coefficient par échantillon. La queue changeait de couleur et de niveau avec la cadence de l'hôte (MetaSynth : 3,5 dB d'écart médian entre cadences).
- **Solution** : pôle défini à 48 kHz puis reporté à la cadence réelle. Rien ne change à 48 kHz.
- **Mesure** : écart médian MetaSynth 3,5 → 0,3 dB, PPG 0,38 → 0,28 dB ; Krypt « Reverse Space » 1,9 → 0,1 dB à 192 kHz.

### Granu, moteur spectral : repliement et pics de calcul
- **Défaut 1** : un partiel que la transposition poussait au-delà de Nyquist était réfléchi vers le bas par la boucle de FOLD, même avec FOLD à 0. Sur C7, des raies fausses à 139 et 1954 Hz, 27 dB sous la fondamentale.
- **Solution** : seul FOLD réfléchit. **Mesure** : raies −50 → −100 dB ; « Formant Keys » sur C7 : énergie hors harmoniques −2 → −45 dB.
- **Défaut 2** : toutes les voix d'un accord calculaient leurs blocs FFT sur le même échantillon, à chaque pas.
- **Solution** : les voix parties ensemble sont réparties sur un demi-pas ; une note seule part sans retard. **Mesure** (FFT 8192, tampon de 128) : pire bloc 97 → 27 % à 8 voix, 183 → 45 % à 16 voix.
- **Compatibilité** : les notes transposées très haut perdent leur timbre replié. Les accords spectraux ne sont plus en phase entre voix : « Formant Keys » environ 1,3 dB plus bas. La 8e voix d'un accord part jusqu'à 19 ms plus tard en FFT 8192 (5 ms en 2048).

### E340 : corps résonant et frappes
- **Défaut** : le gain du corps, sa perte non linéaire, le bruit de frappe et la chute des grains « Scatter » étaient comptés par échantillon. Le corps sortait 3 dB plus fort à chaque doublement de cadence.
- **Solution** : valeurs de référence à 96 kHz (2x à 48 kHz, réglage par défaut), reportées aux autres cadences.
- **Mesure** (128 programmes, 3 positions de note) : programmes à plus de 1 dB d'écart entre 48 et 192 kHz, 39 → 9 ; « Rail » +2,6 → 0,0 dB. Aucun changement à 48 kHz en 2x ; le réglage 1x ou 4x change légèrement de niveau.

## Écarts examinés qui ne sont pas des défauts du moteur
- **Serge « Jaw Harp Bone »** : 10 dB d'écart entre cadences, mais aussi 12 dB à cadence égale selon l'instant de la frappe. Ses modulateurs tournent librement ; sur 12 s les quatre cadences se valent.
- **MetaSynth « Glass Choir », « Ring Machine », PPG « Init », « PWM Strings »** : sur 16 notes, moyennes égales à moins de 0,7 dB, dans la dispersion d'une note à l'autre.

## Reste à examiner
- **EMS** : +0,6 à +1,7 dB à 192 kHz sur « Scraped Wire », « Hollow Pipe », « Wire Harp » (cause non cherchée).
- **Evo « 093 Koto Wood »** : dispersion de 6,7 dB à 192 kHz contre 0,6 dB à 48 kHz.
- **Granu et Krypt mesurés muets** : les échantillons se chargent en arrière-plan et le banc n'attendait pas ; le Krypt était joué hors de ses pads. `lab.py` attend le chargement (`--wait`) et joue la bonne note. Les rendus `dspLab/baseline` de ces deux instruments sont inutilisables.
