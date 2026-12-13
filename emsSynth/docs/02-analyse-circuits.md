# 2. Analyse des circuits : transcription, lecture, vérifications

Chaque module est transcrit en netlist SPICE (`spice/circuits/*.cir`) à partir des dessins Synthi A / AKS (voir 01). La netlist est la forme écrite du dossier technique : ngspice et le moteur C++ (`src/dsp/circuit/`) lisent le même fichier. Trois contrôles successifs :

1. **Lecture** : chaque trait douteux du scan est recoupé sur un second dessin (jeu AKS p. 20–32, manuel p. 41–62, dessins VCS3 propres p. 67–77). Les lectures incertaines sont listées par module.
2. **Points de fonctionnement** : comparés aux tensions **mesurées par EMS** et écrites sur les dessins du manuel (« voltages measured @ osc 250 c/s, AVO 25 V DC »).
3. **Comportement** : comparé aux procédures d'alignement (fréquences, amplitudes, seuils).

Les potentiomètres sont des paramètres 0…1 (`pf`, `pr`, `psh`…). Le sens de rotation n'est pas lisible sur les dessins : il est fixé par le manuel (« Response 10 → oscillation », « vernier 8 > vernier 6 »…), et indiqué en tête de chaque netlist.

## Filtre / oscillateur (carte B, Q20–Q31) — `filter.cir`

Dessins : AKS p. 24, manuel p. 49 (annoté), VCS3/1553/CCT5 p. 73.

### Topologie

- **Convertisseur exponentiel** : paire Q20 (entrée) / Q24 (sortie, base à 0 V), émetteurs communs sur R86 1,5 kΩ vers −9 V. Q21 (PNP) asservit le courant collecteur de Q20 à V_EB(Q21)/R78 (1,8 kΩ, ≈ 0,35 mA) en injectant le complément dans le nœud d'émetteurs ; C54 10 nF sur R78. Le courant de queue de l'échelle vaut donc I0 = I_ref·exp(−V_B20/V_T). Nœud de base : R77 1 kΩ à la masse, R76 10 kΩ (entrée de contrôle, colonne N), R75 82 kΩ (potentiomètre Frequency), R74 47 kΩ (PR6), **C31 10 µF à la masse**.
- **Entrée** : atténuateur R84 8,2 kΩ / R85 2,2 kΩ puis C32 16 µF vers la base de Q22 (polarisée par R82 150 kΩ / R83 27 kΩ).
- **Échelle** : paire Q22 / Q25 (queue = collecteur de Q24) ; Q23 en émetteur suiveur (base sur R80 1 kΩ / R79 4,7 kΩ) alimente le haut de l'échelle, R81 8,2 kΩ vers −9 V. Chaque branche : trois diodes 1N4148 « pull-up » (D10–D12, D17–D19), puis quatre diodes (D13–D16, D20–D23) entre lesquelles sont pris les quatre barreaux **C33–C36 0,1 µF**. La sortie est le barreau du haut (C33).
- **Contre-réaction** : sortie → R88 22 kΩ → base de Q25 (R87 100 kΩ au +12 V). La base de Q25 est ramenée à la masse en alternatif par C37 (100 µF) et le canal du JFET Q26 (2N5163) en parallèle avec R288 1 MΩ. Grille : R89 / R90 220 kΩ (pont depuis le potentiomètre Response, 0 à −9 V), plus une réinjection de la sortie par R100 68 kΩ / R91 1,8 kΩ / C38 47 nF (linéarisation du canal). Response 10 = FET bloqué = contre-réaction maximale.
- **Ampli différentiel de sortie** : Q27 / Q28 (BC169C, dégénérescence R93X 10 kΩ, R93 / R95 68 kΩ), Q29 / Q30 PNP (R96 / R98 2,7 kΩ, R97 470 Ω), Q31 suiveur (R101 470 Ω, R102 2,7 kΩ). Sortie vers le potentiomètre Level par C39 16 µF.

### Vérifications

| Nœud | Mesure EMS (p. 49) | ngspice | moteur C++ |
|---|---|---|---|
| émetteur Q23 | 7,5 V | 7,639 V | 7,640 V |
| collecteur Q22 / Q25 | 4,75 / 4,6 V | 4,583 / 4,464 V | 4,584 / 4,465 V |
| base Q22 / Q25 | 1,5 / 1,75 V | 1,822 / 1,831 V | 1,822 / 1,831 V |
| émetteurs Q27 / Q28 | 5,75 V | 5,706 V | 5,706 V |
| collecteurs Q27 / Q28 | 8,5 V | 8,74 / 8,88 V | 8,74 / 8,88 V |
| émetteurs Q29 / Q30 | 9,25 V | 9,45 / 9,57 V | 9,45 / 9,57 V |
| émetteur de queue (Q24) | −0,5 V | −0,590 V | −0,590 V |
| sortie (émetteur Q31) | 0 V | −0,395 V | −0,395 V |

Écarts compatibles avec un AVO sur le calibre 25 V (résistance interne 500 kΩ : la base de Q22, source 23 kΩ, lit environ 5 % trop bas). La topologie lue est donc confirmée par les mesures d'usine.

Auto-oscillation, Response 10, F = 5, PR6 à mi-course : **1,92 V c-c à 730 Hz** (ngspice 1,921 V / 730,9 Hz ; moteur C++ 1,921 V / 730,9 Hz depuis l'ajout des résistances séries RS / RB / RE / RC / RD des modèles, 1,920 V / 730,0 Hz sans elles). Le manuel donne ≈ 1,5 V c-c « reasonably sinusoidal », et fait régler PR6 pour 261 Hz : c'est l'étape d'alignement reproduite par l'outil d'alignement (05). Pas d'oscillation en dessous de Response ≈ 6,7 (Vp de Q26 = 3,0 V) ; le manuel exige « only above 5 ».

### Points notables

- **C31 10 µF sur la base de l'expo** : la commande de fréquence (bouton et entrée de matrice) est filtrée à environ 18 Hz (R_th ≈ 0,88 kΩ). La modulation de fréquence du filtre à cadence audio est donc fortement atténuée sur l'AKS : c'est le circuit, pas une simplification. Le tracé est identique sur les trois dessins.
- Sensibilité calculée : 0,22 V/octave sans fiche (0,2 V/octave annoncé), 0,27 V/octave avec la fiche de 2,7 kΩ : la résistance de fiche compte.

### Lectures incertaines

- C54 (10 nF, dessin AKS) = C31X sur le dessin VCS3 (valeur non écrite) : on garde 10 nF.
- C37 : 100 µF 12 V (manuel) contre 80 µF (VCS3) : 100 µF.
- R288 : dessinée entre le canal de Q26 et la masse ; rôle confirmé par la note « R288 = 1 MΩ stops filter latching-up ».
- Collecteur de Q29 : relié à −9 V (tracé partiellement masqué) ; sans effet sur le point de fonctionnement vérifié ci-dessus.

## Oscillateur 2 (carte C, Q74–Q89) — `osc2.cir`

Dessins : manuel p. 57 (valeurs Synthi A), AKS p. 30, VCS3 ISS.2 p. 69 (tracé).

### Topologie

- **Expo** : paire appairée Q74 / Q75 (2C746), Q75 base à 0 V, queue R215 1,2 kΩ. Q76 (PNP) asservit le courant collecteur de Q74 à (12 V − V_BE(Q78) − V_EB(Q76))/R214 68 kΩ ≈ 18 µA ; Q78 monté en diode depuis le +12 V. **La référence dépend donc de deux V_BE : la dérive thermique de l'oscillateur en découle physiquement.** Nœud de base : R209 1 kΩ 2 % + PR20 100 Ω (échelle, « tracking ») à la masse, R300 220 kΩ au +12 V, R211 220 kΩ (PR19, fréquence), R212 12 kΩ 2 % (entrée de matrice), R213 47 kΩ 2 % + R291 (S.O.T.) depuis le potentiomètre Frequency ; C63 1 nF de compensation.
- **Intégrateur de Miller** : Q79 (émetteur commun, charge R216 120 kΩ, C64 33 pF) + Q80 suiveur, C65 **15 nF** (47 nF sur le VCS3). Le courant de l'expo décharge le nœud de sommation : la sortie monte en rampe.
- **Commutateur à hystérésis** : Q81 (ME9002, émetteur à −0,6 V par D43) compare une fraction de la rampe (R218 10 kΩ / R221 12 kΩ) ; Q82 (PNP) bascule le nœud S entre ≈ +11,5 V et ≈ −0,3 V (D44 germanium) ; R220 22 kΩ réinjecte S (hystérésis), R219 8,2 kΩ commande **Q77**, qui court-circuite C65 : retour rapide. Seuils calculés : ≈ 2,3 V et 7,6 V. Le cœur produit donc une **dent de scie**.
- **D.C. shifter** : ampli Q83 / Q84 / Q85 en inverseur (R225 15 kΩ depuis la rampe, R226 36 kΩ depuis le potentiomètre Shape, R227 27 kΩ, contre-réaction R228 18 kΩ, C66 330 pF) : nf = 6 − 1,2·rampe − 0,5·V_shape (hors butées).
- **Redresseur** : Q86 (PNP, émetteur sur R233 15 kΩ) convertit nf en courant vers R232 / R234. Quand nf dépasse ≈ 3,4 V, Q86 sort de saturation et la pente s'inverse : c'est ce **repli** qui transforme la dent de scie en triangle. Le réglage Shape déplace le point de repli le long de la rampe (dent de scie → triangle → dent de scie inversée). Q87 suiveur → sortie « sine/tri ».
- **Carré** : Q88 compare nf (R237 10 kΩ / R238 36 kΩ), Q89 suiveur. La largeur d'impulsion suit Shape.

### Vérifications

Balayage de Shape (ngspice, vernier ≈ 7, PR19 / PR20 au milieu, f ≈ 441 Hz) :

| Shape (0…1) | fraction montante du triangle | rapport cyclique du carré |
|---|---|---|
| 0,0 | 0,73 | 0,30 |
| 0,2 | 0,49 | 0,56 |
| 0,4 | 0,26 | 0,79 |
| 0,5 | 0,15 | 0,91 |

La lecture est confirmée : le circuit produit bien rampe → triangle → rampe inversée et la largeur d'impulsion qui suit. Le centrage sur « 5 » dépend de R226 / R228, **sélectionnées au test** (« Resistors R226 and R228 are the relevant ones to set the shape », p. 58) : l'outil d'alignement les choisit comme l'atelier EMS.

### Cadran du potentiomètre de fréquence

Le calcul montre que le cadran « slow motion » n'utilise que 2/3 de la course (Hinton : « the slow motion pots only use 180 of the 270 degrees ») : 2 divisions = 3 octaves, comme l'exige le manuel (vernier 6 → 261 Hz, 8 → 2088 Hz), seulement si le cadran couvre 2/3 de la piste. La position de ce secteur sur la piste n'est pas documentée : elle est fixée par l'alignement (261 Hz à 6 avec PR19 dans sa course).

### Lectures incertaines

- R300 220 kΩ vers +12 V (présente sur le dessin Synthi A, remplacée par R210 vers 0 V sur le VCS3).
- D44 (germanium) entre la masse et le nœud S : clamp bas du commutateur (tracé confirmé sur les deux dessins).
- Les sorties des potentiomètres de niveau (5 kΩ log) sont en continu : « Osc 2 and 3 waveforms are not symmetrical with respect to zero volts ».

## Oscillateur 1 (carte C, Q59–Q72) — `osc1.cir`

Dessins : manuel p. 55 (valeurs Synthi A), VCS3/ISS.2/CCT8 p. 70 (tracé propre).

### Topologie

- **Cœur** identique à l'oscillateur 2 : expo Q59 / Q60 (2C746) servo Q61 / Q63, R181 68 kΩ ; intégrateur Q64 / Q65, C59 15 nF, R183 120 kΩ, C58 33 pF ; remise à zéro Q62 (ME9002) par R186 8,2 kΩ ; commutateur Q67 / Q68 (R191 10 kΩ, R192 22 kΩ, R193 10 kΩ + **PR17**, D32, R195 5,6 kΩ, R194 2,7 kΩ, D33 Ge, R196 8,2 kΩ). Synthi A : R301 220 kΩ au +12 V, R305 47 Ω + R176 1 kΩ 2 % à la masse (pas de PR16), pas de D31.
- **Dent de scie** : rampe → D30 (DK10, germanium) → nœud X (R185 4,7 kΩ) → R187 10 kΩ → Q66 suiveur (R189 470 Ω, R190 2,7 kΩ) → VR13.
- **Triangle** : Q69 (PNP, émetteur R198 9,1 kΩ, collecteur R199 22 kΩ, C1 33 pF base-collecteur sur le Synthi A) attaqué par X. Sur une moitié de la rampe Q69 est saturé (le collecteur suit X), sur l'autre il est actif (le collecteur descend avec un gain −R199/R198) : **la rampe est repliée en triangle**. PR17, en déplaçant le seuil bas du commutateur, règle la symétrie de ce triangle (cercle « ∿ SHAPE » sur le dessin).
- **Conformateur sinus** : amplificateur opérationnel discret, paire Q70 / Q71 (R202 5,6 kΩ ; entrée inverseuse = base de Q70, entrée non inverseuse = base de Q71 sur R204 10 kΩ à la masse), étage de gain Q72 (PNP, R203 1 kΩ, charge R205 2,7 kΩ). Contre-réaction : R207 27 kΩ ∥ C62 1 nF ∥ chaîne de 4 + 4 diodes 1N4148 tête-bêche (D34–D41), R206 68 kΩ aux bornes d'une paire. Entrées sommées : triangle (R200 15 kΩ), potentiomètre Shape VR38 (R197 68 kΩ), −9 V (R201 47 kΩ). Gain petit signal −1,8 et compression douce par les diodes : le triangle devient sinus. Shape décale le triangle par rapport aux seuils des diodes : sinus → sinus aplati d'un côté ou de l'autre. Sortie par R208 220 Ω vers VR11.

### Vérifications

| Réglage | Résultat (ngspice) |
|---|---|
| Shape 0,5, PR17 0,5 | sinus 3,3 V c-c, DHT 5,5 % (H2 5,1 %, H3 1,6 %) |
| Shape 0,3 / 0,7 | DHT 32 % / 43 % : sinus aplati en haut / en bas |
| PR17 0,1 / 0,3 / 0,5 | DHT 16,6 % / 5,5 % / 5,5 % ; au-delà de 0,6 le seuil bas passe sous le minimum de la rampe et l'oscillateur se bloque |

Conforme au manuel : « good sine near 5 » sur le réglage de forme, « Ramp shape is not controllable ». Le réglage d'usine de PR17 est reproduit par l'outil d'alignement (minimum de distorsion à Shape 5). Les amplitudes du manuel (≈ 1,5 V c-c) sont mesurées sur la ligne 3 de la matrice, où sinus et rampe sont sommés par R292 3,3 kΩ / R293 2,7 kΩ : à comparer après la modélisation du réseau de lignes (04).

## Oscillateur 3 (carte C, Q90–Q105) — `osc3.cir`

Dessins : AKS p. 31, manuel p. 59–60, VCS3/1552/CCT10 p. 68 (tracé propre, qui confirme aussi la lecture de l'oscillateur 2 : Q102 PNP émetteur sur R267 15 kΩ, collecteur sur R268 33 kΩ / R266 27 kΩ vers la base de Q103 ; Q104 / Q105 pour le carré).

Même topologie que l'oscillateur 2 : C69 1 µF (oscillateur basse fréquence), R245 100 kΩ (PR21), R246 10 kΩ (entrée), R247 39 kΩ (potentiomètre), R259 12 kΩ, R261 15 kΩ. **C70 = 1 nF** : remède documenté par EMS à l'instabilité « furry triangle » (p. 60, « C70 330pF change to 1nF »). Pas de trim d'échelle.

Au sommet de la course, le courant de l'expo est limité par la queue R249 1,2 kΩ (≈ 7 mA) : la fréquence plafonne à ≈ 1,1 kHz. Le cadran (10 → 500 Hz) reste en dessous.

## Loi de commande des oscillateurs (mesures ngspice, fiche 2,7 kΩ, 27 °C)

| | mesure | spécification |
|---|---|---|
| Osc 1 | 0,282 V/octave (689 → 313 → 142 Hz pour 0 / +0,32 / +0,64 V) | 0,32 V/octave |
| Osc 2 | 0,281 V/octave | 0,32 V/octave |
| Osc 3 | 0,26 V/octave (6,60 → 3,26 Hz pour +0,26 V) | 0,26 V/octave |
| Osc 2, potentiomètre | 2,27 octaves par 0,1 de piste → **3,03 octaves pour 2 divisions** sur un secteur de 2/3 de piste | 3 octaves (vernier 6 → 8) |

- **Polarité** : une tension positive **abaisse** la fréquence (et la coupure du filtre). C'est imposé par la topologie : la commande attaque le transistor de référence de la paire expo (Q59, Q74, Q90, Q20), dont le courant est asservi ; le transistor de sortie a sa base à la masse. Le potentiomètre de fréquence monte donc vers le −9 V. Conséquence pour le KS : son convertisseur (ou l'ampli d'entrée 1) doit inverser. Vérifié avec ces modules (06).
- **Écart de 12 % sur 0,32 V/octave** : la pente est fixée par V_T (∝ température absolue) et par le diviseur R212 (12 kΩ + fiche) / R209 (1 kΩ + PR20). À 27 °C on trouve 0,28 V/oct ; dans un boîtier chaud (≈ 40 °C), 0,29. PR20 (0–100 Ω) ne couvre que +10 %. L'écart n'est **pas** corrigé à la main : le modèle garde la pente du circuit, et le KS se règle sur elle comme l'atelier le faisait (trims d'échelle du KS). Le chiffre de 0,32 V/oct est sans doute arrondi ou mesuré avec un autre câblage. Point ouvert, à recouper avec des mesures de machines réelles si on en trouve.

## Modulateur en anneau (carte B, Q32–Q37, IC4) — `ringmod.cir`

Dessins : manuel p. 51 (valeurs Synthi A), VCS3/1552/CCT6 p. 72 (tracé propre).

### Topologie

- **Entrées** : suiveurs Q32 (A, colonne E) et Q33 (B, colonne F), R103 / R107 10 kΩ à la masse, R105 / R110 6,8 kΩ.
- **Cellule de Gilbert** : quad IC4 TAB101. Bases extérieures (broches 3 et 7) **reliées entre elles sur le Synthi A** (lien absent du dessin VCS3), bases intérieures (broche 5) reçoivent A par C42 2,5 µF / R108 6,8 kΩ. Polarisation commune ≈ 1,08 V par R121 2,2 kΩ / R124 220 Ω, puis R122 / R123 470 Ω. A est donc atténué d'un facteur ≈ 20 avant le quad : la paire du haut travaille en régime tanh, pas en commutation.
- **Paire basse** Q34 / Q35 (2C746 appairés), bases à la masse par R115 / R116 2,7 kΩ ; B arrive sur Q34 par C44 2,5 µF / R112 6,8 kΩ. Émetteurs : R117 / R118 1 kΩ, PR10 1 kΩ entre les deux (curseur au collecteur de Q36), **R119 220 Ω en parallèle sur PR10**. Source de courant Q36 : base à −7,15 V (R125 27 kΩ / R126 1,8 kΩ + D24), R120 10 kΩ → 124 µA.
- **Sortie asymétrique** : collecteurs broche 2 (R113 47 kΩ) et broche 6 (R114 33 kΩ, non utilisée). Q37 PNP en émetteur commun (R127 220 Ω, R128 1,2 kΩ), gain ≈ 47k × 1,2k / 220 → sortie par C45 16 µF vers VR6. Charges inégales et sortie d'un seul côté : c'est l'origine de l'asymétrie du modulateur VCS3 (Hoffmann-Burchardi, DAFx-09).
- **Trims d'équilibrage** : PR8 (B réinjecté sur les bases du quad par R111 220 kΩ / C43 47 nF), PR9 (A réinjecté sur la paire basse par R106 220 kΩ / C41 47 nF), PR10 (équilibre des émetteurs), PR11 (curseur à la masse, équilibre continu entre broches 3 / 7 et 5).

### Lecture corrigée

Première lecture : R119 entre le nœud R117 / PR10 et l'émetteur de Q36. Le circuit ne fonctionne pas ainsi (Q36 bloqué, courant de queue 0,77 mA par R120 seul, Q37 saturé, sortie collée). Zoom à 500 dpi : le retour de R119 **croise** la patte d'émetteur de Q36 **sans point de jonction** (le point est au-dessus du croisement) et rejoint le nœud PR10 / R118. R119 est donc en parallèle sur PR10, ce qui réduit la plage du trim ; c'est la seule lecture qui polarise l'étage. Points de fonctionnement obtenus : broche 2 9,95 V, broche 6 9,99 V, émetteur de Q36 −7,75 V, courant de Q37 5,9 mA, sortie continue −1,95 V (avant C45).

### Vérifications

| Essai | Résultat (ngspice, composants appariés, trims au milieu) | Spécification |
|---|---|---|
| A = 261 Hz, B = 1,5 kHz, 1,5 V c-c chacun par fiche 2,7 kΩ | sortie 6,5 V c-c ; bandes 1239 / 1761 Hz ; produits d'ordre 3 à −30 dB | sortie 6 V c-c max |
| A seul, B seul (2 V c-c) | réjection 99 dB (A), 75 dB (B) | ≈ 60 dB après réglage, −50 dB annoncés |

Avec des composants parfaitement appariés, la réjection dépasse la spécification. Les tolérances du profil Vintage / Factory (V_BE du quad, β, résistances 5 %) la dégradent, et l'outil d'alignement règle PR8–PR11 comme l'atelier : « PR9 / PR8 : 2ᵉ harmonique, PR10 / PR11 : fondamentale ». La fuite résiduelle obtenue sert de vérification.

## Générateur de bruit (carte C, Q106–Q109) — `noise.cir`

Dessins : manuel p. 61 (valeurs Synthi A), VCS3/1553/CCT11 p. 67.

### Topologie

- **Source** : jonction émetteur-base de Q106 (2N5172 « select », base à 0 V, collecteur en l'air) en **avalanche**, alimentée par le courant d'émetteur de Q107. Ce courant est fixé par Q108 : la chute sur R278 47 kΩ reste égale à un V_BE, d'où ≈ 13–17 µA.
- **Amplificateur** : Q107 (base découplée par C71 16 µF + PR22 10 kΩ ; vu du bruit, c'est un étage base commune), Q108 PNP (2N4289), Q109 (charge R283 330 Ω + R284 1 kΩ, compensation C72 330 pF). Contre-réaction continue R280 470 kΩ depuis le point R283 / R284. Le retour de R284 **croise** le rail 0 V sans point sur les deux dessins : il va au collecteur de Q109, pas à la masse.
- **Réseau de couleur** : R285 / C73 47 nF (passe-bas, nœud C29), R286 / C74 47 nF (branche passe-haut, nœud C31), réunis par R287 2,7 kΩ ; VR27 « colour » 10 kΩ lin entre les deux nœuds, curseur à la masse ; sortie par C75 100 µF vers VR26 « level » 5 kΩ log → ligne 7.

### Vérifications

| | Résultat (ngspice) |
|---|---|
| Points de fonctionnement | Q106 7,01 V (BV), Q107 17 µA, Q109 14,6 mA, collecteur −5,5 V |
| Couleur 5 | réponse plate ± 0,5 dB de 30 Hz à 20 kHz : **bruit blanc** (« Colour control on 5, max output ») |
| Couleur 0 / 10 | passe-bas (−3 dB ≈ 1,2 kHz) / passe-haut (−30 dB à 30 Hz) |
| Gain bruit de jonction → sortie, couleur 5 | 37 dB (PR22 = 10 k), 43 dB (milieu), 72 dB (PR22 = 0) |

### Ce qui n'est pas lu sur les dessins (hypothèses déclarées)

- **H-NZ1, tension d'avalanche** : 7,0 V. La fiche du 2N5172 donne seulement BVEBO ≥ 5 V. Le circuit impose Vz > 6,2 V : en dessous, le point R283 / R284 descend assez pour saturer Q109. EMS sélectionnait les transistors. La valeur influence le point de fonctionnement, pas le spectre.
- **H-NZ2, densité de bruit de la jonction** : ce n'est pas une donnée de composant (EMS triait les transistors). Elle est **calibrée sur la procédure d'alignement** : 3 V c-c en sortie, PR22 à mi-course, couleur 5. Cela donne ≈ 28 µV/√Hz, un ordre de grandeur normal pour une jonction E-B en avalanche à ≈ 15 µA. Le bruit d'avalanche n'est pas gaussien : les profils Vintage / Experimental ajoutent une composante de microplasma (impulsions aléatoires, « lumpy or crackly sounding noise diodes should be rejected ») dont le taux est un paramètre de profil, nul en Factory.
- SPICE ne simule pas le bruit en transitoire : `noise.cir` expose une source `vnz` en série avec la jonction. Le moteur temps réel y injecte le bruit modélisé (03, 07).

### Entrée du mètre (colonne B)

Q57 suiveur, R170 470 kΩ (Synthi A ; « watch out for the resistor R170… »), redresseur Q58 / D28 / D29, PR14 zéro. Pour la matrice, la colonne B est donc une charge de 470 kΩ. Le mètre est un élément d'interface : modèle de l'aiguille (galvanomètre amorti du second ordre) au moment de l'interface.

## Générateur d'enveloppe (carte B, Q38–Q50) — `env.cir`

Dessins : manuel p. 47 (valeurs Synthi A, annotations « Q45 3.5–4.0 or > 1.5 adjust R143 », « Q48 Vp 2.5–3.0 », PR13 « threshold set », PR7 2M5 « zero signal rejection »), VCS3/ISS.2/CCT4 p. 74 (tracé propre).

### Topologie (blocs nommés par EMS)

- **Intégrateur clampé** (attaque et décroissance) : C46 1 µF (tantale) en Miller autour de Q41 / Q42 (paire, queue R136 47 kΩ) + Q43 PNP (R137 15 kΩ, C47 1 nF). Le nœud `s` est une masse virtuelle et `int` la sortie. La jonction B-E de Q40 (collecteur en l'air) clampe `int` à ≈ −0,77 V : c'est la fin de l'attaque. Au repos, `int` est en butée haute (≈ +11,9 V). **L'enveloppe est donc « vers le bas » dans le circuit** : l'attaque fait descendre `int`, la décroissance le fait remonter.
- **Attaque** : SW (collecteur de Q47) → VR10 « Attack » (1 MΩ log, rhéostat) → D25 → R135 2,2 kΩ → `s` : courant constant, rampe linéaire. Le fil de D25 **croise** la ligne SW sans point de jonction (zoom 600 dpi sur les deux dessins). Sinon VR10 serait court-circuité par D25.
- **Décroissance exponentielle** (« anti-log decay control summer ») : paire Q38 / Q39, Q39 base à la masse et collecteur sur `s` ; base de Q38 sur R130 1 kΩ, R129 47 kΩ (PR12), R131 56 kΩ (VR8 « Decay »), R132 10 kΩ (colonne L). Queue R134 2,7 kΩ, et R133 2,7 kΩ vers SW, qui coupe la paire pendant l'attaque.
- **Minuterie « on / off »** (« RC integrator ») : C48 2,5 µF du +12 V au nœud `g45`, R143 1 MΩ à la masse. VR7 « Off » + D50 (DK10) chargent `g45` depuis la sortie trapèze par R306 1 kΩ quand le trapèze est haut ; VR9 « On » + D51 le déchargent quand il est bas. Le bouton Attack S5 relie `g45` au +12 V par R146 1 kΩ. L'entrée de déclenchement du KS arrive sur B29 (`g45`).
- **Commutateur à hystérésis** : Q45 (2N5163, suiveur de source, R144 8,2 kΩ) → R145 8,2 kΩ → base de Q46 ; R147 33 kΩ depuis SW (réaction positive), **R148 12 kΩ sélectionnée au test (10–18 kΩ)** ; Q46 (émetteur sur D26 / R149) commande Q47 PNP ; SW clampé à −0,4 V par D27 (DK10), R150 8,2 kΩ ; lampe L2 24 V 20 mA sur SW.
- **Sortie trapèze** : Q44 suiveur de `int` × 1,8k / 2,27k (R138 / R139), R141 2,7 kΩ → VR12 5 kΩ log → ligne 11.
- **Modulateur linéaire (VCA)** : JFET canal P Q48 (2N5461, Vp 2,5–3,0 V), grille = fraction PR13 de `int`, clampée par D28 (DK10). Son canal ramène l'émetteur de Q49 à la masse par C50 16 µF : gain = (1 + R155 47k / r_canal) × R151 / (R151 + R152). Q50 PNP en sortie (R156 2,7 kΩ), R157 220 Ω, C51 16 µF → VR11 5 kΩ log → ligne 12. PR7 2,5 MΩ réinjecte l'entrée sur l'émetteur (annulation de la fuite) ; C52 330 pF sur R152.

### Vérifications (ngspice)

| Essai | Résultat | Manuel / spécification |
|---|---|---|
| Attaque, VR10 à 0 / pente à 1 MΩ | 2,4–2,7 ms / 1,1 s (11,4 V / 1 MΩ dans 1 µF pour 12,7 V) | 2 ms – 1 s |
| Décroissance mini (VR8 à 0) | 4,2 ms (2,9 mA de queue) | 3 ms |
| 0.0.0.0 | le trapèze oscille seul, ≈ 100 Hz | oscille (« ≈ 90 % of the maximum », PR12) |
| On max en recyclage, R148 = 10 / 14 / 18 kΩ | 0,72 / 1,37 / 2,47 s | « 2,5 s in auto recycle » |
| Off max, R148 = 10 / 14 / 18 kΩ | pas de recyclage / 1,77 / 1,08 s | « if Off time infinite, increase R148 » |
| On max, R148 = 15 kΩ, Vp(Q45) = 3,5 / 4,0 V | 0,87 / 1,75 s | « Vp for Q45 … is critical » |
| VCA ouvert / fermé, 1,5 V c-c en entrée | 5,75 V c-c / 7,0 mV c-c (PR7 au milieu, non réglé) | sortie ≥ entrée ; fuite ≤ 5 mV après PR7 |

Le comportement du manuel est reproduit qualitativement **et** dans ses compromis : R148 échange le temps On contre le temps Off exactement comme le décrit la procédure, et Vp(Q45) déplace fortement les deux. L'outil d'alignement choisit donc R148 dans 10–18 kΩ pour obtenir On ≈ 2,5 s en recyclage (et ≈ 5 s au bouton), puis PR12 pour la fréquence à 0.0.0.0, puis PR7 pour la fuite.

### Points ouverts

- **Off max ≈ 1–1,8 s une fois On réglé, contre « 10 ms – 5 s » dans la fiche commerciale.** Le manuel de service ne chiffre pas Off. C48 est un électrolytique d'époque (tolérance typique −20 / +50 %) et VR7 un 1 MΩ log ±20 % : ces tolérances entrent dans les profils. Pas de correction ad hoc.
- **Décroissance max** : ≈ 7 s avec PR12 au milieu, contre « 0.0.10.5 : Decay > 15 s ». Elle dépend de PR12 (réglé à l'étape 0.0.0.0) et du courant de base de Q41, qui s'ajoute au courant de Q39 quand celui-ci tombe sous le µA : c'est une limite physique du montage. À revérifier après l'alignement de PR12.
- Lampe L2 : résistance à chaud 1,2 kΩ (24 V / 20 mA). Le filament froid tire davantage au premier allumage : modèle thermique décrit en 03.
- Pente de la commande de décroissance (colonne L) : calcul ≈ 0,24 V/octave avec la fiche, contre 0,4 V/octave annoncés ; mesure à faire avec l'outil de validation (05).

## Amplificateurs d'entrée (carte B, Q51–Q56) — `inamp.cir`

Sources : manuel p. 53 (valeurs Synthi A) et p. 54 (texte) ; dessin VCS3 p. 71 (courants annotés).

### Topologie

Ampli opérationnel discret inverseur, un par canal :
- paire différentielle Q51 / Q52 (BC169C), base de Q52 à 0 V, queue R160 100 kΩ vers −9 V ;
- charge R161 15 kΩ ∥ C53 10 nF (compensation) ;
- étage de sortie Q53 (2N4288, PNP) avec R162 2,7 kΩ vers −9 V ;
- contre-réaction R159 100 kΩ vers le nœud d'entrée, R158 470 Ω entre ce nœud et la base de Q51 ;
- sortie par R163 220 Ω, puis VR25 « Level » 5 kΩ log, puis ligne 8 (canal II : VR24 → ligne 9).

Trois entrées sommées sur le nœud d'entrée :
- micro J1 par C105 2,5 µF ;
- haut niveau J3 par R307 (47 kΩ sur le Synthi A, 100 kΩ sur le VCS3 ; la valeur Synthi A est retenue) ;
- sortie temps réel du clavier KS, par 100 kΩ dans le cordon (gain −1).

### Vérifications (ngspice et moteur C++ identiques)

- **Courants** : Q53 3,3 mA, Q51 25 µA, Q52 59 µA. L'annotation VCS3 donne 3,5 mA / 83 µA / 20 µA / 43 µA ; 43 µA correspond au courant de R161 (V_BE(Q53) / 15 kΩ).
- **Haut niveau** : gain 2,08. Pour 2 V c-c en entrée, 4,17 V c-c en sortie (manuel : « 4V at the output »). Bande passante plate à 20 kHz, −3 dB à 525 kHz.
- **Décalage DC** : −66 mV (manuel : ≤ 200 mV).
- **Micro** : 50 mV c-c par une source de 470 Ω donnent 3,9 V c-c, soit un gain de 78 (manuel : « 50mV should give 5V p.p », −2,2 dB). La valeur idéale 100 kΩ / 940 Ω vaudrait 106 ; c'est le gain en boucle ouverte limité de l'ampli discret qui ramène à 78. Écart conservé, non corrigé.

## Canaux de sortie (carte A, Q12–Q15, A3, Q110/Q111) — `outamp.cir`

Sources : manuel p. 43 (valeurs Synthi A) et p. 44 (alignement) ; jeu AKS p. 20 (même carte, « Output Amps Board A ») ; dessin VCS3 p. 76 pour les parties communes (le VCS3 emploie un autre circuit intégré, IC2, et pas d'étage germanium).

### Topologie

- **Entrée** : PB17 (colonne de matrice, 10 kΩ à la masse), suiveur Q12, C16.
- **« Filter »** :
  - branche haute R36 2,7 kΩ + C17 47 nF ;
  - branche basse R37 2,7 kΩ / C18 47 nF / R38 2,7 kΩ ;
  - VR29 10 kΩ lin entre les deux branches, curseur à la masse. 0 = passe-bas, 5 = plat, 10 = passe-haut.
- **Modulateur à FET** :
  - Kp, puis R42 470 kΩ, puis N19 (drain de Q14 2N5163, source à la masse), puis C19 16 µF, puis l'émetteur de Q15 (PNP).
  - La base de Q15 est prise sur R45 3 kΩ / R46 15 kΩ depuis Kp, elle suit donc Kp/6.
  - L'émetteur de Q15 est l'entrée d'un étage à transimpédance : 741 (A3) avec l'entrée inverseuse sur le collecteur de Q15 ; R47 150 kΩ vers −9 V fixe le courant de repos (60 µA) ; contre-réaction R48 100 kΩ de la sortie vers l'émetteur ; C81 10 pF.
  - Loi : Vout ≈ (Kp/6)(1 + 100 kΩ / r_ds) − (100 kΩ / 470 kΩ)·Kp. FET pincé : les deux termes se compensent presque, c'est la diaphonie résiduelle. Sinon, le gain est proportionnel à la conductance du FET, donc linéaire en tension de commande.
- **Sommateur de commande** :
  - Q13 (2N4288, PNP), base à une diode sous la masse (D8, R41) : l'émetteur est un nœud de somme à environ 0 V, compensé en température.
  - Entrées : VR33 « Level » 5 kΩ log depuis +12 V par R303 56 kΩ (filtré par C103 10 µF) ; PB31 par R302 10 kΩ ; Kp par R39 220 kΩ (signal réinjecté sur la grille, ce qui linéarise r_ds).
  - Collecteur : R40 47 kΩ vers −9 V et PR4 2,5 MΩ vers la masse ; le curseur de PR4 attaque la grille de Q14.
- **Sortie** :
  - broche 6 du 741, puis R298 47 Ω et suiveurs germanium complémentaires Q110 AC176K / Q111 AC153K ;
  - C22 100 µF, puis panoramique (R43 / R44 1 kΩ, VR32 1 kΩ lin, curseur à la masse), puis R52 / R54 1 kΩ vers les sorties J8 droite / J7 gauche, partagées avec le canal 2 par R53 / R55 ;
  - haut-parleur : R50 15 Ω et R49 47 Ω, puis A11, puis LS1 25 Ω, puis Z (R51 8,2 kΩ à la masse, C23 100 µF à −9 V) ;
  - S1 « pan ext. » renvoie A11 sur la ligne 1 (PB1) par C107 1 µF / R309 18 kΩ.

### Vérifications (ngspice ; alignement selon la p. 44)

- **PR4** :
  - Manuel : « trim for minimum signal breakthrough », Level à 0.
  - Mesure : le FET reste pincé jusqu'à PR4 ≈ 0,656, puis conduit brusquement. Diaphonie au plateau : −63,5 dB, soit 0,8 mV c-c pour la rampe pleine de l'osc. 1 (manuel : ≤ 5 mV c-c).
  - Réglage d'usine retenu : PR4 = 0,657. C'est le bord du pincement, là où la diaphonie est la plus faible avant que le FET ne conduise.
- **Niveau 5** :
  - Mesure : 1,18 V c-c sur la sortie signal, pour une rampe de 1,5 V c-c sur la ligne par une fiche de 2,7 kΩ (panoramique au centre).
  - Manuel : « around 1V p.p ».
- **Loi de niveau** (sortie J, 1 kHz, en dB par rapport à la source) :

  | Level | 0 | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 | 9 | 10 |
  |---|---|---|---|---|---|---|---|---|---|---|---|
  | dB | −63,5 | −42,2 | −21,1 | −13,0 | −7,1 | −2,1 | +2,4 | +6,7 | +10,7 | +14,7 | +18,0 |

- **Écrêtage** :
  - En haut : à la limite du 741 (+9,9 V).
  - En bas : à la coupure de Q15 (environ +2 V en attaque forte).
  - Asymétrique, harmoniques paires dominantes : c'est le timbre de saturation du canal de sortie.
  - Sortie J : 2,8 V c-c en surcharge.

### Points ouverts

- **H-OUT1, broche 3 du 741** :
  - Lecture : les deux dessins de carte la relient au nœud A3 / broche 4, c'est-à-dire −9 V. Un 741 dont l'entrée est au rail négatif ne fonctionne pas, et R47 n'aurait alors aucune tension à ses bornes.
  - Choix : broche 3 prise à 0 V, comme la base de Q52 des amplis d'entrée.
  - Validation : le gain au niveau 5 (1,18 V c-c contre « around 1V ») et la diaphonie confirment ce choix.
- **H-OUT2, point de repos et excursion** :
  - Mesures : sortie de l'ampli à +6,67 V DC ; excursion maximale sur J de 1,3 V c-c (panoramique au centre) à 1,9 V c-c (panoramique d'un côté) avant écrêtage.
  - Manuel : « DC offset across loudspeaker is 1.8V » et « at least 2.5V p.p ».
  - Analyse : la fenêtre d'excursion est bornée par la coupure de Q15 et le rail du 741, elle ne dépend pas du point de repos. Une sortie au repos à 1,8 V serait incompatible avec cette topologie. Le point de mesure du « 1,8 V » n'est donc pas identifié.
  - Non corrigé.
- **Stabilité** :
  - Avec la dynamique des cartes AC127 / AC128 (fT de 160 à 265 kHz, CJC de 200 à 250 pF), l'ampli oscille au repos vers 28 kHz, dans ngspice comme dans le moteur. Le test de diaphonie du manuel exclut ce comportement.
  - Cause : la marge de phase est faible. La boucle passe par R48 vers le nœud C20 1 nF / R47, et le pôle des suiveurs s'y ajoute.
  - Correction : les cartes QAC176K / QAC153K reprennent les données publiées des vraies pièces (fT ≈ 1 MHz, Ccb ≈ 100 pF). Avec elles, l'ampli est stable au repos et à tous les niveaux.
  - La marge reste faible, ce qui est cohérent avec la consigne du manuel « check for instability of Output Amps by driving hard ». Le profil Vintage pourra l'explorer (dispersion des germanium).
- **741** : macromodèle de type Boyle construit avec les primitives du moteur, à partir des valeurs typiques de la fiche technique (A0 2e5, GBW 1 MHz, SR 0,5 V/µs, Ib 80 nA). La limitation de courant de sortie n'est pas modélisée (ce sont les suiveurs qui portent la charge).
- **VR33, loi log** : approximation f(x) = (81^x − 1)/80 (10 % de la piste à mi-course, courbe A usuelle). La piste réelle n'est pas documentée (H-POT1).

## Alimentation (bloc secteur + régulateurs de la carte A) — `psu.cir`

Sources : manuel p. 41 (schéma Synthi A) et p. 42 (texte d'alignement) ; dessin VCS3 p. 77.

### Topologie

- **Redresseur flottant** : le pont D1–D4 alimente C101 1000 µF, R301 15 Ω 5 W et C102 2400 µF. Sa borne négative A1 *est* le rail −9 V ; le 0 V est synthétisé.
- **Pré-régulateur Q110 (TIP31)** :
  - base maintenue à deux diodes (D48 / D49) au-dessus de +12 V par R5 1 kΩ ;
  - émetteur, puis R302 (5,6 Ω ∥ 5,6 Ω ∥ 15 Ω, choisi au test), puis +12 V ;
  - c'est une source de courant d'environ (2 V_D − V_BE)/R302 vers le nœud +12 V.
- **Régulateur shunt +12 V** :
  - référence D5 HS2062 (6,2 V) + R1 1 kΩ, sur l'émetteur de Q2 (2N4288) ;
  - base de Q2 sur R7 1,5 kΩ / R8 1 kΩ, avec PR1 10 kΩ en parallèle (curseur sur la jonction) ;
  - Darlington Q3 / Q4 à travers R6 50 Ω 5 W : il absorbe ce que les charges ne prennent pas.
- **Régulateur shunt du 0 V** :
  - Q5 (2N4288), émetteur au 0 V ;
  - base sur R14 2,7 kΩ / R15 1,8 kΩ, avec PR2 en parallèle, entre +12 V − V_D6 et −9 V ;
  - Darlington Q6 / Q7 (BFY51) à travers R13 33 Ω 5 W ;
  - le manuel le dit : « −9V rail is parasitic on the +12V supply ».
- **+11 V des amplis de sortie** : suiveur Q1 (BFY41), collecteur sur R9 15 Ω. Le canal de sortie (`outamp.cir`) est donc alimenté en +11,31 V et non en +12 V ; seul VR33 est dessiné sur le +12 V.

### Vérifications

Les ratios des diviseurs confirment la lecture, sans aucun ajustement :
- R8/(R7+R8) avec PR1 couvre le rapport 0,432 qu'exige une zener de 6,2 V pour obtenir +12 V ;
- R15/(R14+R15) = 0,40 place la base de Q5 à −V_BE quand le rail est à −9 V.

Charge mesurée sur les netlists (points de repos, potentiomètres de façade compris) :

| Rail | Charge |
|---|---|
| +12 V | 187 mA |
| −9 V | 197 mA |
| +11 V | 22 mA (deux canaux de sortie) |

Résultats après alignement (PR1 = 0,461, PR2 = 0,571 pour +12,000 V et −9,000 V ; R302 = 1,3 Ω, voir H-PS4) :

| Grandeur | Mesure | Référence du manuel |
|---|---|---|
| Régulation de charge, +20 mA sur +12 V | −0,6 mV | ±0,1 V avec le clavier branché |
| Régulation de charge, +20 mA sur −9 V | +0,5 mV | ±0,1 V avec le clavier branché |
| Ondulation à 100 Hz, rail +12 V | 34 µV c-c | « much less than 5mV » |
| Ondulation à 100 Hz, rail −9 V | 54 µV c-c | « much less than 5mV » |
| Ondulation à 100 Hz, rail +11 V | 50 µV c-c | — |
| Ondulation sur C101 | 2,38 V c-c | — |
| Décrochage (C101 en continu) | 28,7 V | — |

**Conséquence pour le temps réel** : les rails sont idéaux à mieux que 1 mV, sans couplage entre modules par l'alimentation. Le moteur temps réel n'a pas à modéliser l'alimentation. C'est un résultat mesuré, pas une simplification.

Le ronflement de sortie décrit p. 42 (creux à 100 Hz, 2 mV typique, 5 mV max sur la sortie signal, filtres à 10, sorties 10.0.10.10) ne sort pas du schéma : l'ondulation des rails est 50 fois plus faible. Il vient du câblage (retours de masse, rayonnement du transformateur). Si on veut ce défaut, il faudra l'ajouter comme artefact documenté et calibré sur ce relevé, en option (profil Vintage), et pas comme un effet du circuit.

### Hypothèses et points ouverts

- **H-PS1, D5 HS2062** : zener de 6,2 V (numéro de type, et plage de PR1). Carte BZX84C6V2, sans le coefficient de température TBV1, que le moteur n'implémente pas.
- **H-PS2, transformateur** : non documenté. Le secondaire est fixé pour 33 V moyens sur C101 au secteur nominal (crête 37,5 V, enroulement 1 Ω). Deux contraintes encadrent ce choix :
  - C102 (35 V) reste sous sa tension nominale à +10 % du secteur ;
  - la régulation tient jusqu'à −13 % du secteur, alors que la p. 42 annonce −23 %, ce qui demanderait environ 37 V et dépasserait les 35 V de C102 à +10 %.
  - Ces deux exigences ne sont pas conciliables avec la charge estimée : point ouvert.
- **H-PS3, R12** : valeur illisible. On prend 330 Ω, comme R4 dans le régulateur symétrique.
- **H-PS4, R302 et charge** :
  - Avec les trois résistances en parallèle (2,27 Ω) et des diodes silicium pour D48 / D49 (HS1395, type inconnu), le pré-régulateur fournit 0,20 A, moins que la charge estimée (0,23 A) : le +12 V tombe à 10,7 V.
  - R302 étant choisi au test, l'outil d'alignement le fixe pour laisser au shunt Q4 une marge d'environ 30 mA : 1,3 Ω.
  - Soit la charge réelle est plus faible que l'estimation, soit D48 / D49 chutent davantage. Non tranché.
- **Noms des réglages** : la p. 42 attribue le +12 V à PR2 et le −9 V à PR1, alors que le dessin place PR1 dans la boucle +12 V. L'outil d'alignement règle les deux rails sans dépendre des noms.
- **Cartes** :
  - BFY41 : carte 2N3053 (même classe) ;
  - BFY51 : carte Philips, NK à 0,5 ;
  - TIP31 : carte TIP31C, RB figée à RBM, la modulation de RB n'étant pas implémentée ;
  - pont : carte 1N4001.

## Modules restants

**Réverbération : hors périmètre** (décision de l'utilisateur, 2026-12-05). La carte réverbération n'est pas modélisée. Ligne 14 et colonnes G (entrée réverbération) et M (mix) : absentes de la matrice du plugin.

**Clavier / séquenceur KS : hors périmètre** (décision de l'utilisateur, 2026-12-05). Le dessin 102/12 n'est pas transcrit. Le jeu et le déclenchement viennent du MIDI, par des sources ajoutées côté plugin dans la matrice (hauteur de note, gate, vélocité, molette, aftertouch, pitch bend), documentées comme ajouts hors EMS. L'interface reprend le clavier à l'écran des autres plugins RNODE (`juce::MidiKeyboardComponent`, comme dans bouclaSynth et evoPlugin). L'entrée temps réel du KS sur l'ampli d'entrée 1 (100 kΩ dans le cordon) n'est pas utilisée.

**Joystick : hors périmètre** (décision de l'utilisateur, 2026-12-05). Les lignes 15 et 16 de la matrice sont libres pour les sources MIDI.

**La transcription des cartes est terminée** pour le périmètre retenu : filtre, trois oscillateurs, modulateur, bruit, enveloppe, amplis d'entrée, canaux de sortie, alimentation.

## Concordance moteur C++ / ngspice

Même netlist, même point de fonctionnement : écart ≤ 1 mV sur tous les nœuds vérifiés (filtre, bruit, modulateur, enveloppe, amplis d'entrée et de sortie, alimentation, y compris la zener en avalanche et les transistors de puissance), y compris la jonction en avalanche (7,01391 / 7,01392 V). Un écart de 20 mV sur le clamp germanium de l'enveloppe (8 mA de lampe dans RS = 2,42 Ω du DK10) a conduit à intégrer les résistances séries des modèles au moteur. Auto-oscillation du filtre : 1,921 V c-c / 730,9 Hz dans les deux. Coût : 9,3 s de calcul pour 0,6 s de signal à 200 kHz : ce moteur sert de référence et de rendu hors ligne, pas de moteur temps réel.


Canal de sortie en transitoire (1 kHz, de l'attaque linéaire à l'écrêtage) : mêmes harmoniques à 0,1 dB près, écart RMS de 8 à 50 mV sur un signal de 3 à 8 V c-c. Les écarts se concentrent sur les fronts d'écrêtage, avec un pas fixe de 2 µs côté moteur contre un pas adaptatif côté ngspice.

Alimentation en transitoire (secteur 50 Hz, pont, 1,5 s) : moyenne et ondulation sur C101 de 24,0434 V et 2,382 V c-c dans les deux moteurs, ondulation des rails à 1 µV près. Le moteur a besoin, au moment des commutations du pont, de sous-pas allant jusqu'à h/4 : l'outil `circuit_tran` divise désormais le pas par deux récursivement en cas d'échec de Newton.
