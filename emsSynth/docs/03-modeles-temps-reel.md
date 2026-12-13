# 3. Modèles temps réel : réductions, validation, écarts

Le moteur temps réel (`src/dsp/`) ne contient aucune valeur inventée. Chaque module est l'une des deux choses suivantes :
- son réseau de composants, résolu tel quel ;
- une réduction ajustée sur les références ngspice de `spice/circuits/` (scripts `spice/extract_*.py`, ajustements `tools/fit_*.py` / `tools/make_*_tables.py`, tables générées dans `src/dsp/tables/`).

Toute approximation porte un identifiant (H-…), recensé à la fin de ce document. Les références sont simulées à 27 °C avec la fiche 2,7 kΩ, après l'alignement de la notice de service.

## Architecture

- Le moteur tourne au rythme de l'hôte ×1 / ×2 / ×4 (qualité eco / normal / high). La décimation passe par la cascade de demi-bandes de la suite (`Oversampling.h`), et aucune allocation n'a lieu dans `process()`.
- **Matrice** (`Matrix.h`) : un vrai réseau résistif. Chaque ligne est une source de Thévenin (curseur du potentiomètre de niveau et résistances série), chaque fiche une résistance de 2,7 kΩ. Chaque colonne a son impédance d'entrée et sa tension à vide, mesurées sur ngspice (docs/02). Le réseau est résolu quand une fiche ou une résistance de ligne change. Par échantillon, il ne reste qu'un produit matrice-vecteur creux.
- Chaque module lit les colonnes et écrit ses lignes avec un échantillon de retard, ce qui correspond à la boucle de réinjection de la matrice.
- Un module dont aucune ligne de sortie ne porte de fiche n'est pas calculé : il n'est pas entendu, son état est figé et sa sortie lue à 0.
- **Coût** (Apple Silicon, 48 kHz, mono, banque d'usine) : environ 4,3 % d'un cœur en eco, 9 % en normal, 17 % en high.
- **Mise sous tension.** À la préparation, le moteur tourne une seconde sans note ni entrée, sortie jetée (50–90 ms de calcul). Les condensateurs de liaison se chargent ainsi à leur point de fonctionnement (C22 100 µF : τ = 0,15 s). Sans cette étape, une note jouée dans les 50 premières millisecondes s'ajoute au « thump » de mise sous tension : crête doublée, mesurée sur Sump Cowbell.
  - Un changement de qualité réinitialise le moteur sur le fil audio, suivi d'une mise sous tension courte de 0,1 s (3 à 12 ms de calcul, une seule fois).
- **Fuite du VCA de l'enveloppe.** Fermé, le VCA garde un gain de 0,006 (table `env.cir`). Sur les patchs à bruit, le bruit passe donc sous l'enveloppe fermée : environ −52 dB crête après une frappe à la banque d'usine. C'est le circuit, ce n'est pas corrigé.

## Oscillateurs 1–3 (`Osc.h`, `tables/OscTables.h`)

- **Réduction.** Ce sont les formes d'onde du circuit lui-même. Une période par sortie est chargée par son potentiomètre de niveau 5 kΩ, à 11 positions de Shape, à la fréquence de référence. La loi fréquence/cadran est extraite colonne ouverte, et la tension de colonne est un décalage exact du cadran : les deux entrent sur la même base de l'expo (divisions par volt mesurées).
- **Limitation de bande.** Une copie par octave, tronquée en harmoniques à partir de la FFT de la période et construite une fois. Avec le suréchantillonnage, aucun harmonique ne dépasse 0,45 fs.
- **Alignement.** La position du secteur du cadran est résolue avec le trimmer à mi-course (H-OSC4). Pour l'osc 2, R227 vaut 15 kΩ (H-OSC5).
- **Écart.** H-RT1 : la forme d'onde à la fréquence de référence est utilisée à toutes les fréquences. Le retour de rampe dure environ 1 µs, soit moins de 1 % de la période jusqu'à environ 10 kHz.

## Filtre / oscillateur (`Filter.h`, `tables/FilterTables.h`)

- **Réduction.** Échelle à diodes de type Civolani–Fontana, avec le réseau de contre-réaction de l'AKS en composants : R88 22 kΩ, R87 100 kΩ, C37 100 µF, canal de Q26 ∥ R288 1 MΩ, loi ohmique du JFET avec Vto −3,015 V. La résolution est trapézoïdale par Newton, avec un jacobien 5×5 et un tanh rationnel (erreur < 1e-4).
- **Paramètres ajustés sur `filter.cir`.** Gain de boucle P = 128,0, échelle de pulsation 1,0876, courbure de sortie c2 = 0,0587, pente de paire m = 1,043.
- **Validation (`tools/filter_check.cpp`).**
  - fréquence d'oscillation à 2 cents près sur toute la course de F ;
  - seuil d'oscillation 6,3 (ngspice 6,3) ;
  - en saturation, H1 à 3–6 % près, H2 à 1–2 dB près.
- **Écarts déclarés.**
  - L'amplitude d'oscillation est constante en F (1,89 V c-c). Dans ngspice, elle va de 1,39 V à 2,12 V c-c.
  - H3 est environ 3 dB trop fort en saturation.
- **Seuil sur le moteur complet.** Mesuré patch par patch par `make_presets.py --render` : 6,22–6,24 selon F, soit 0,06–0,08 sous la référence à F 5.
- **Hauteur dépendante de l'amplitude.** À pleine frappe, l'échelle sonne plus bas (jusqu'à environ 8 demi-tons sur les pings graves) et remonte en s'amortissant. C'est une propriété du modèle non linéaire, pas un réglage. Les pings sont accordés sur l'anneau petit signal.

## Générateur d'enveloppe (`Envelope.h`, `tables/EnvTables.h`)

- **Intégrateur.**
  - Attaque : source de courant à travers le rhéostat et D25.
  - Decay : paire anti-log avec le Thévenin du nœud n38, d'où l'entrée colonne L.
- **Minuterie.**
  - C48 au nœud g45, résolu implicitement (Euler implicite).
  - D50/D51 (DK10) + R306, et le bouton par R146 1 kΩ.
  - La diode en série avec sa résistance est résolue sous forme fermée (fonction W de Lambert, à la précision machine).
  - Le Newton de la minuterie utilise la pente analytique à travers le nœud du trapèze.
- **Bascule de Schmitt.** Seuils mesurés sur les fronts transitoires : +1,622 V / −1,531 V.
- **Nœud du trapèze.**
  - Q44 ne fait que fournir du courant ; R141 2,7 kΩ vers −9 V, charge de 5 kΩ.
  - Bouton tenu avec On à 0 : le trapèze monte à environ 2,3 V, comme sur ngspice.
- **Modulateur.** o50 = G(int)·colD + D(int) (tables extraites), puis le passe-haut C51. Le terme D(int) est le « thump » de commande du circuit.
- **Cadence dans le moteur.**
  - L'intégrateur, la minuterie et la bascule tournent à fs hôte / 4 (attaque ≥ 7,9 ms).
  - Le modulateur et le trapèze tournent au rythme audio, int et trapèze interpolés linéairement.
- **Validation (`tools/env_check.py`, 8 transitoires ngspice).**
  - Fronts de la bascule à 0,1 ms près.
  - Erreur efficace du trapèze 0,04–0,41 V (moyenne 0,20 V sur 10 V d'excursion).
  - Périodes de recyclage : 32,34 / 32,40 ms (−0,2 %), 469,6 / 464,9 ms (+1,0 %), 10,12 / 10,16 ms (−0,4 %).
  - Pour les cas auto-oscillants, la comparaison commence au deuxième front montant : ngspice part de son point de fonctionnement à la mise sous tension, et son premier cycle arrive tard.
- **Lois de temps des cadrans** (`tools/env_law.cpp` → `spice/data/env_law.json`, utilisées par la banque) :

  | cadran | 0 | 5 | 10 |
  |---|---|---|---|
  | attaque (90 % du trapèze) | 7,9 ms | 90 ms | 0,85 s |
  | on (trapèze à 10 % de son pic) | 3 ms | 0,52 s | 5,0 s |
  | decay (signal −40 dB) | 13 ms | 28 ms | 8,8 s |
  | période de recyclage (A, On, D à 0) | 10 ms | 0,135 s | (interrupteur off) |

## Bruit (`Modules.h`, `tables/MiscTables.h`)

- **Source.** Bruit de jonction gaussien blanc de 28 µV/√Hz (H-NZ2, calibré sur les 3 V c-c de l'alignement).
- **Ampli.** Gain G = 371,7 derrière Rs = 20 Ω, ajustés sur l'AC de `noise.cir`.
- **Réseau de couleur.** En composants (R285–R287, C73, C74, VR27), puis C75 et VR26.
- **Générateur.** xorshift128+ initialisé par splitmix64 : deux graines voisines donnent des suites décorrélées (corrélation mesurée < 0,12).

## Modulateur en anneau (`Modules.h`)

- **Réduction.** out = K·f(A)·g(B) + fuites, avec des limiteurs généralisés x/(1+|x/v|^p)^(1/p). Pour A : v = 0,916 V, p = 2,47. Pour B : v = 0,708 V, p = 4,92. K = 11,545.
- **Ajustement.** Sur les bandes latérales de `ringmod.cir`, 0,05 dB efficace (bande latérale 2,528 V contre 2,491 V sur ngspice au point extrême).
- **Couplages.** Entrées par C42 / C44, sortie par C45.

## Amplificateurs d'entrée

Inverseurs de gain −2,08, offset −66 mV, limités aux rails de l'amplificateur discret (`inamp.cir` ; moteur et ngspice identiques, docs/02).

## Canaux de sortie (`Modules.h`, `tables/OutTables.h`)

1. Colonne A (C), puis le suiveur Q12 (gain 0,9906).
2. Réseau de tonalité en composants (C16, R36–R38, C17, C18, VR29), avec une charge au point Kp ajustée à 16 362 Ω. L'erreur est de 0,01 dB sur toute la course du bouton Filter.
3. VCA : table 2D de gain (Level × tension de colonne O, 21 × 15 points ngspice), interpolée en log. Le cadran Level est lissé par C103 10 µF sur le Thévenin du curseur.
4. Ampli (`OutputAmp`) : le circuit Q14 / C19 / Q15 / 741 réduit à deux états, la charge de C19 (16 µF) et la tension du nœud P2 (C20 1 nF, R47). Repos 6,671 V, butées −7,40 / +9,68 V, balayage du 741 0,5 V/µs. La table de gain donne la conductance du canal de Q14.
   - Dans la plage du 741, le courant de Q15 est fixe : tout ce qui part par C19 revient par R48. Aucun calcul itératif.
   - En butée, la boucle est ouverte. L'émetteur de Q15 ne conduit que dans un sens : la surcharge charge C19, et P2 part vers −9 V. La sortie reste collée en haut 10 à 25 ms après un coup fort, puis le son revient.
   - Vérification : `spice/check_out.py <ems_out_check>` (18 sinus, 2 salves). Erreur d'onde en surcharge −13 à −35 dB (96 kHz), contre −1 à −19 dB pour l'ancienne limitation statique. H2 à ±0,6 dB de ngspice dès que l'ampli écrête ; l'ancienne loi en donnait 1 à 24 dB de moins.
5. Retour vers la ligne 1 (2) par C107 1 µF / R309 18 kΩ, haut-parleur coupé.
6. Sorties signal par C22, puis le réseau de panoramique, résolu avec les deux canaux ensemble (R43/R44, VR32, R52–R55, charge de ligne 10 kΩ, H-OUT3).

## MIDI et clavier (docs/04)

- **KEY sur les colonnes de fréquence.** Décalage de cadran d'un demi-ton par demi-ton, à travers la pente locale de la loi de l'oscillateur ou du filtre. Suivi mesuré sur une octave :
  - pings à filtre : 11,9–12,3 demi-tons ;
  - métaux : 12,1 demi-tons.

  L'anneau sous l'oscillation suit une loi un peu différente de la table d'oscillation qui sert de pente.
- **KEY sur les autres colonnes.** 0,25 V/octave (H-MIDI2).
- **Molette et aftertouch.** Sources idéales de 0 à 3 V.
- **trigMode 2.** Appui de 3 ms (H-MIDI3).

## Registre des hypothèses

| Id | Hypothèse | Effet | Où |
|---|---|---|---|
| H-POT1 | Potentiomètres log : f(x) = (81^x − 1)/80 (10 % à mi-course), la piste réelle n'étant pas documentée | lois des niveaux et des rhéostats 1 MΩ de l'enveloppe | `Modules.h`, `Envelope.h` |
| H-OSC4 | Le secteur de 2/3 de course du cadran vernier est placé de sorte que le trimmer soit à mi-course pour 261 Hz à 6 (osc) / 5 (filtre) | position absolue des cadrans de fréquence | `extract_osc.py`, `extract_filter.py` |
| H-OSC5 | R227 = 15 kΩ (note de marge) : avec 27 kΩ, aucune paire R226/R228 ne centre Shape 5 | forme de l'osc 2 | `osc2.cir` |
| H-RT1 | Forme d'onde des oscillateurs prise à la fréquence de référence | retour de rampe < 1 % jusqu'à 10 kHz | `Osc.h` |
| H-RT2 | (levée) Le coude de limitation de l'ampli de sortie est remplacé par le circuit. Reste approché : Ebers-Moll sans effet Early pour Q15, saturation à VCE = 60 mV, pas de limite de courant du 741 | quelques dB sur H3 en surcharge extrême | `Modules.h` |
| H-ROW1 | Lignes 5/6 (osc 3) : curseurs directs, pas de résistance série lue sur les dessins | charge de la matrice par l'osc 3 | `Engine.h` |
| H-NZ2 | Densité de bruit 28 µV/√Hz, calibrée sur l'alignement (3 V c-c) | niveau du bruit | `MiscTables.h` |
| H-MIDI2 | KEY hors colonnes de fréquence : 0,25 V/octave | ampleur de KEY sur L, D, O… | `Engine.h` |
| H-MIDI3 | trigMode 2 : appui de 3 ms sur le bouton Attack | déclenchement en coup unique | `Engine.h` |
| H-OUT3 | 0 dBFS = 1 V sur les sorties signal, chargées par 10 kΩ | niveau absolu de sortie | `Engine.h`, `Modules.h` |
| H-PROF1 | résistances fixes ±5 %, distribution uniforme dans la bande | profils | `Profile.h` |
| H-PROF2 | condensateurs film / céramique ±10 %, tantale ±20 % (classes usuelles de l'époque, non lues sur les schémas) | profils | `Profile.h` |
| H-PROF3 | vieillissement Vintage des électrolytiques et tantales : ±20 %, la limite d'endurance des fiches techniques (pas une dérive mesurée). Pas de vieillissement des résistances : aucune source ne chiffre la dérive du film carbone sur des décennies | profil Vintage | `Profile.h` |
| H-PROF4 | alignement en deux points sur les sensibilités linéaires ; R290 traité comme une résistance continue 0–10 kΩ | profil Vintage | `Engine.h` |
| H-PROF5 | une résistance de fiche par trou (les fiches réelles se déplacent) | profils | `Engine.h` |

## Profils (`Profile.h`, `tables/SensTables.h`)

Une instance = un instrument : un jeu de valeurs de composants tiré d'une graine. Le profil et la graine appartiennent à l'instance (état du DAW) ; charger un preset ne les change pas.

- **Factory** : valeurs nominales des transcriptions. Rendu identique, au bit près, au moteur d'avant les profils (vérifié sur trois presets).
- **Vintage** : chaque composant passif est tiré dans sa classe de tolérance, puis l'**alignement du manuel de service** est appliqué avec les réglages de l'atelier, puis les électrolytiques et tantales vieillissent.
- **Experimental** : les mêmes tirages, bandes de tolérance × 3 (choix de conception, pas une affirmation sur des pièces réelles), sans alignement (réglages à mi-course).

Le tirage d'une pièce ne dépend que de (graine, nom de la pièce) : l'instrument Experimental d'une graine est son instrument Vintage aux écarts étirés, et ajouter une pièce à la liste ne change pas les autres.

### Ce qui est tiré

| Classe | Bande | Source | Pièces |
|---|---|---|---|
| Résistances | ±5 % | H-PROF1 | toutes les résistances fixes des oscillateurs, du filtre, de l'enveloppe, du bruit, des sorties, de la matrice |
| Résistances 2 % | ±2 % | Hinton (oxyde métallique) | R176, R209 (échelle des oscillateurs 1 / 2) |
| Fiches | blanche ±5 %, rouge ±2 % | Hinton | une résistance par trou de la matrice (H-PROF5) |
| Condensateurs film / céramique | ±10 % | H-PROF2 | C59, C65, C69, C33–C36, réseaux de couleur et de tonalité… |
| Électrolytiques | −20 / +50 % | docs/02 | C37, C32, C39, C48, C51, C75, C16, C22 |
| Tantale | ±20 % | H-PROF2 | C46 |
| Potentiomètres | piste totale ±20 % | docs/02 | VR7, VR9, VR10, VR11, VR26, VR27, VR29, potentiomètres de niveau des lignes |
| Vieillissement (Vintage) | ±20 % de plus | H-PROF3 | électrolytiques, tantale |

La distribution est uniforme dans la bande (H-PROF1) : rien ne documente la répartition réelle des lots.

### Comment les tirages agissent

- **Oscillateurs** : chaque résistance et condensateur fixe a été décalé de ±2 % seul dans ngspice (`spice/extract_sens.py`, différences centrées). On mesure d log2 f / d ln(valeur) à 5 positions du cadran. Le moteur somme les écarts au premier ordre et recalcule sa table fréquence / cadran ; aucun coût au temps réel.
- **Alignement des oscillateurs (Vintage)**, comme le manuel : fréquence au cadran 6 (osc 1 / 2, 261 Hz) ou 8 (osc 3, 63 Hz) par PR15 / PR19 / PR21, et échelle « 3 octaves pour 2 divisions » au cadran 8 par R290 (osc 1, sélectionnée au test, en série avec R180 : ne peut qu'ajouter, 0–10 kΩ) ou PR20 (osc 2, 0–100 Ω). L'oscillateur 3 n'a pas de réglage d'échelle (« no scale preset »). Résolution en deux points sur les sensibilités (H-PROF4).
- **Filtre** : même extraction sur la réponse en petits signaux (AC, Response 6, F 3 / 5 / 7 / 9). On en tire la fréquence de résonance et l'amortissement 1/2Q.
  - L'écart d'amortissement devient un **décalage équivalent du cadran Response** (amortissement mesuré −0,39 par division). Il déplace le seuil d'oscillation.
  - La part de la variation de fréquence que ce décalage porte déjà est retirée de l'écart de la loi : le modèle temps réel déplace lui-même la fréquence avec Response.
  - Le diviseur de grille de Q26 (R89 / R90) est appliqué **exactement** au modèle : il met à l'échelle la tension de grille. Au premier ordre, il faussait Experimental (voir la validation).
  - PR6 réaligne 261 Hz à F 5 en Vintage. Le seuil d'oscillation n'a pas de réglage : il varie d'un instrument à l'autre.
- **Enveloppe, bruit, sorties, matrice** : les modèles temps réel contiennent les composants ; ils prennent directement les valeurs tirées (C46, C48, R143, rhéostats VR7 / VR9 / VR10, réseaux de couleur et de tonalité, condensateurs de liaison, fiches, potentiomètres et résistances série des lignes). Le niveau de bruit reste aligné par PR22 dans tous les profils.

### Validation (`tools/profile_check.py`)

Pour chaque graine, tous les composants des oscillateurs et du filtre sont tirés **en même temps** dans ngspice, avec les réglages d'alignement calculés par le moteur, puis comparés à la prédiction du moteur.

8 graines par profil, écart du moteur à ngspice (oscillateurs : 5 cadrans, en cents ; filtre : F 3 / 5 / 7 / 9).

| | Vintage | Experimental |
|---|---|---|
| Osc 1 : écart du tirage (eff.) / erreur eff. / erreur max | 64 / 3,7 / 8 c | 495 / 33 / 92 c |
| Osc 2 | 30 / 9,6 / 23 c | 800 / 66 / 152 c |
| Osc 3 | 221 / 12 / 33 c | 727 / 71 / 323 c (haut de course de l'osc 3) |
| Filtre, fréquence de résonance : erreur max | 23 c | 139 c |
| Filtre, décalage du seuil : erreur max | 0,013 division | 0,20 division |

- **Vintage tient au premier ordre**, sauf deux non-linéarités traitées à part.
  - Le diviseur R89 / R90 est appliqué exactement.
  - Le **déséquilibre de l'échelle** est corrigé au second ordre. L'ampli de sortie Q27 / Q28 lit l'échelle en différentiel ; la boucle continue (R88 → Q25) annule son décalage en déséquilibrant les deux jambes de l'échelle. La fréquence de résonance est alors une fonction non linéaire d'une seule coordonnée, u = V(l5) − V(r5) au point de repos : tous les tirages de R92–R95 et une source de décalage en série tombent sur la même courbe, à 20–30 cents près. Sans cette correction, l'erreur Vintage sur la fréquence du filtre atteignait 240 cents.
- **Seuil d'oscillation du filtre**, en Vintage : ±0,23 division de Response autour du nominal. Une graine sur huit oscille déjà vers Response 6 ; la vérification AC ne voit que la valeur absolue de l'amortissement et ne peut pas juger ces instances (elle les signale).
- **Erreur des oscillateurs après alignement** : sur le circuit complet, la fréquence au cadran de référence reste à quelques cents (jusqu'à 14 c) de la cible, puisque l'alignement est calculé sur le modèle linéaire.
- **Experimental** : le premier ordre garde la forme et l'ordre de grandeur (erreur de 5 à 10 % de l'écart). C'est un profil de conception, pas la reproduction d'un instrument réel.
- **Banque d'usine** : les pings sont réglés au seuil d'oscillation du profil Factory. Sur un instrument Vintage, ce seuil se déplace : certains pings deviennent des oscillations entretenues, d'autres s'éteignent plus vite. Ce n'est pas corrigé : c'est la différence d'instrument que le profil doit montrer.

Un changement de profil ou de graine réinitialise le moteur, comme un changement de qualité (mise sous tension courte de 0,1 s).

## Banque d'usine : réglage sur le moteur

`tools/make_presets.py --render` règle la banque sur le moteur temps réel, jamais sur des valeurs supposées.
- **Seuil d'oscillation, par ping.** Il est cherché par dichotomie sur la Response. Le ping est placé à la même distance de ce seuil que dans la table de résonance de ngspice, et la molette va jusqu'au bord.
- **Hauteur des pings, sur l'anneau petit signal.** Gain de résonance mesuré : spectre de la frappe divisé par celui du même patch à Response 0, avec les mêmes graines de bruit.
- **Hauteur des membranes.** Mesurée par autocorrélation.
- **Lois de temps de l'enveloppe.** Elles viennent de `spice/data/env_law.json`.
- **Volumes, sur 8 frappes successives.** Le bruit continue de tourner entre les frappes, si bien que chacune en prend un morceau différent. La crête d'un ping varie ainsi d'un facteur 3,5 d'une frappe à l'autre, comme sur l'instrument. La médiane des valeurs efficaces vise −20 dBFS, et la plus forte crête des 8 frappes, sur chaque canal, reste sous −3 dBFS.
- **Résultat.** Médianes de −29 à −20 dBFS ; les patchs de bruit les plus calmes sont limités par leur facteur de crête.

## Ce qui reste ouvert

- L'amplitude d'oscillation du filtre ne varie pas avec F, et H3 est trop fort en saturation (voir plus haut).
- Profils : les transistors gardent leurs cartes (V_BE, β, Vp du JFET non tirés) ; la sensibilité de colonne (divisions par volt) reste nominale ; l'enveloppe n'est pas réalignée (R148, PR12) ; voir « Profils ».
- R148 = 18 kΩ (choix de lecture, docs/02) reste à confirmer sur un schéma plus net.
