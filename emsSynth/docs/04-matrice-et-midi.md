# 4. Matrice, ajouts MIDI et banque d'usine

## Périmètre retenu (décisions de l'utilisateur, 2026-12-05)

- Pas de réverbération à ressort : ligne 14, colonnes G et M absentes.
- Pas de clavier / séquenceur KS (dessin 102/12 non transcrit).
- Pas de joystick : les lignes 15 et 16 sont libres.
- Le jeu vient du MIDI. L'interface reprend le clavier à l'écran des autres plugins RNODE (`juce::MidiKeyboardComponent`, notes 24–96, couleurs RNODE, `MidiKeyboardState` fusionné dans `processBlock`, comme bouclaSynth et evoPlugin).

## Matrice du plugin (`src/dsp/Params.h`)

- **13 colonnes** : A, C, D, E, F, H, I, J, K, L, N, O, P (B le mètre, G et M la réverbération sont retirées).
- **16 lignes** : 1 à 13 comme sur l'AKS, puis les sources MIDI.
- **Fiches** : 0 vide, 1 blanche (2,7 kΩ 5 %), 2 rouge (2,7 kΩ 2 %, « precision »). Le réseau de fiches (charge mutuelle des fiches d'une colonne, colonnes non virtuelles) est modélisé côté moteur. Ce n'est pas un mélangeur idéal.

### Sources MIDI (ajouts hors EMS, déclarés)

| Ligne | Source | Tension |
|---|---|---|
| 14 KEY | note + pitch bend (± `bendRange` demi-tons), octave (`keyOctave`) | accordée par colonne : le moteur la met à l'échelle de chaque destination (I, J : 0,28 V/oct mesurés ; K : 0,26 ; N : celle du filtre) pour qu’un demi-ton du clavier donne un demi-ton, comme un clavier étalonné. La polarité est inversée pour une note plus haute = plus aiguë (une tension positive abaisse la fréquence sur l'AKS, docs/02) |
| 15 MOD WHL | molette (CC1) | 0 à +3 V |
| 16 AFTERT | pression (canal, ou la plus forte pression polyphonique) | 0 à +3 V |

### Déclenchement (`trigMode`)

- **0** : l'enveloppe ne part que de son propre cycle ou de la matrice.
- **1** (défaut) : note-on = bouton Attack, et la touche tenue le garde enfoncé.
- **2** : note-on seul, en coup unique : un appui de 3 ms sur le bouton Attack (H-MIDI3), la durée de la touche est ignorée.

Les familles à coup unique de la banque (pings, frappes, métaux, membranes, chaos) sont en mode 2. En mode 1, la touche tenue garde le bouton enfoncé. Avec On à 0, cela maintient l'intégrateur en bas et soulève le trapèze à environ 2,3 V (comportement du circuit, `env.cir`). Le son reste alors tenu et la frappe n'arrive qu'au relâchement. Les moteurs (055–064) restent en mode 1 : la touche tenue est le rythme.

Le moteur est monophonique, comme l'instrument. Priorité à la dernière note, avec redéclenchement.

### Assignations de contrôleurs (demande de l'utilisateur : « mappe des paramètres sur modwheel, aftertouch et bend »)

- Quatre sources : molette, aftertouch, pitch bend, vélocité.
- Chacune a **deux emplacements**, `<src><n>Dest` (0 = aucun, sinon 1 + l'index du bouton) et `<src><n>Amt` (−10 à +10 divisions de cadran).
- Effet : la source déplace le bouton du panneau de cette quantité, avec butée à 0–10.
- Le bend agit dans les deux sens, et en plus sur la ligne KEY.
- La vélocité est échantillonnée au note-on.

Ce sont des déplacements de boutons. Le moteur les applique donc à travers les mêmes lois que le panneau : la molette sur Response suit la loi mesurée du filtre, avec son seuil d'oscillation.

## Banque d'usine (`tools/make_presets.py` → `presets/factory/*.emspreset`)

La première banque (64 percussions sur l'AKS seul : pings, frappes de bruit, métaux, membranes, chaos, moteurs) a été remplacée le 2026-12-06. Elle a été jugée trop uniforme (« un sinus qui claque ou une bouffée de bruit »). La banque actuelle utilise les extensions et met toutes les modulations dans la matrice : voir docs/05, « Banque ». Ce qui suit reste vrai pour le cœur AKS.

### Mesures qui ont fixé la banque (`filter.cir`, ngspice)

Seuil d'auto-oscillation du filtre à F = 5 : **Response ≈ 6,3**. En dessous, le filtre sonne puis s'éteint :

| Response | T60 | hauteur de la résonance |
|---|---|---|
| 5,5 | 25 ms | 504 Hz |
| 6,0 | 20 ms | 655 Hz |
| 6,1 | 30 ms | 697 Hz |
| 6,2 | 90 ms | 751 Hz |
| 6,25 | (oscille) | 768 Hz |

Au-dessus du seuil, l'oscillation est pleine : 1,92 V c-c, de 6,4 jusqu'à 10.

Conséquences pour la banque :
- **La fenêtre des pings est étroite** (6,1 à 6,24). Les résonances longues passent par les membranes (oscillation ouverte par l'enveloppe), pas par un ping.
- **Aucun filtre au-dessus du seuil n'atteint les sorties sans passer par l'enveloppe** (colonne D). Sinon le patch sifflerait en continu ; le générateur le vérifie pour les frappes.
- **La résonance sous le seuil est plus grave** que la loi d'oscillation, d'environ 0,6 octave : l'accord se fait au rendu.

## Interface (plug-in)

- **PANEL / MATRIX** : les modules dans l'ordre du panneau (cadrans 0–10, unités du Synthi), et la matrice 16 × 13.
  - Un clic fait passer une fiche de vide à blanche, puis rouge, puis vide ; un clic droit la retire.
  - Le survol nomme la liaison (ligne > colonne).
  - Les lignes MIDI (14–16) sont en bleu.
- **EXPRESSION / MIDI** : les deux emplacements de chaque source (molette, aftertouch, bend, vélocité), le mode de déclenchement, la plage du bend et l'octave de KEY.
- **En-tête** : presets usine (lecture seule, intégrés au binaire) et utilisateur (`~/Library/Audio/Presets/RNODE/EmsSynth/*.emspreset`, même format que la banque), volume en dB (0,5 dB par pas, 70 = 0 dB), qualité Eco / Normal / High, oscilloscope.
- **Bas de fenêtre** : le clavier de la suite (do 0 à do 6).
- **ANALOG PROFILE** (page EXPRESSION / MIDI) : profil Factory / Vintage / Experimental et graine (0–9999). Ils appartiennent à l'instance : l'état du DAW les garde, les presets les écrivent mais ne les rechargent pas, et ils ne marquent pas un preset comme modifié. Un changement relance le moteur (mise sous tension courte). Détails dans docs/03, « Profils ».
- **Niveau des pings** : la banque est réglée sur l'anneau amorti. Un ping qui passe en oscillation entretenue, parce qu'on monte Response ou parce que le seuil d'un instrument Vintage / Experimental est plus bas, sort bien au-dessus de 0 dBFS : Cellar Tom à Response 10 atteint une crête de 5,1 en Factory. C'est l'étage de sortie du circuit (0 dBFS = 1 V, H-OUT3). Il n'y a pas de limiteur ajouté.
