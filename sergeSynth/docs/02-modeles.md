# 2. Modèles en temps réel

Tout est en volts réels, en double précision, alimentations ±12 V. Le code de référence est
`src/dsp/Modules.h` ; les écarts mesurés sont dans `04-validation.md`.

## Niveau de preuve

- **S** : réduction comparée à une simulation ngspice de notre netlist du circuit.
- **V** : déduit des valeurs du schéma, sans simulation de comparaison.
- **C** : comportemental, d'après une loi publiée (catalogue, fiche).

ngspice emploie des modèles génériques (2N3904 / 3906, 1N4148, macro-modèles d'ampli op et de LM3900). Un
bon accord avec SPICE valide la réduction mathématique, pas la ressemblance avec un appareil réel.

| Circuit | Preuve | Méthode |
|---|---|---|
| DSG / DTG | S | Intégrateur 22 nF alimenté par deux paires différentielles, courant de queue = sortie de l'ampli d'erreur. Pas implicite en forme fermée, charge des bases dans les diviseurs, instants de crête, de END et de déclenchement interpolés dans l'échantillon |
| VCM ODD | S (cellules), V (OTA) | Entrée OTA en tanh, courant de commande avec coude de jonction, RC 82k / 150p, puis les six cellules à diodes réunies en une fonction statique tabulée, antidérivée exacte et ×2 local |
| VCM SQUEEZE | S (limiteur), V | OTA, limiteur à diodes implicite avec sa capacité, inversé une fois dans une table |
| VCM EVEN | S | Trois redresseurs Norton, chacun avec son ampli de polarisation, sa capacité de liaison et sa mémoire de 1 µF |
| VCFQ | S (fréquence), V | Variable d'état trapézoïdale sans retard, écrêtage des trois amplis, bascule de percussion rebouclée sur LOW |
| RESONANT EQ | S | Dix bandes du second ordre dans une même contre-réaction, résolues ensemble sans retard ; la résistance de source de chaque potentiomètre déplace sa bande |
| NTO | S (triangle), V | Rampe avec temps de remise à zéro, minimum à diodes, sinus CA3080, mise en forme Norton, sync par couplage sur la référence du comparateur, FM linéaire |
| SSG, RING, COMP, SCHMITT | V | OTA chargeant une capacité (Euler implicite, Newton) ; OTA commandé par paire ; seuils et pentes du LM3900 |
| RANDOM SOURCE | V, C | Bruit filtré par les pôles du schéma, rampe modulée par le bruit, SSG interne |
| VCA, UAP | C, V | 12 dB/V, unité à 5 V, fermeture rapide sous 0,5 V, gain maximal 2 ; asymétrie des deux moitiés de la cellule |
| PROCESSOR, MIXER, PEAK/TROUGH | C | Sommes avec saturation et pente d'ampli 741 ; maximum à coude de quelques mV |

## D'où vient la chaleur

Aucun étage « analogique » n'est ajouté et il n'y a pas de bouton pour cela. Il reste ce que font les circuits :

- **Harmoniques dépendant du niveau** : paires différentielles, diodes, coude des amplis, asymétrie des cellules.
- **Compression** : courant de queue limité du DSG, limiteur de SQUEEZE, boucles du VCFQ et de l'égaliseur contre leurs rails.
- **Mémoire électrique** : capacités de liaison propres à chaque entrée AC, 1 µF de EVEN, récupération de l'ampli d'erreur du DSG.
- **Dérive lente et cohérente** : une température de pièce commune (σ 1,1 K, constante 180 s) et un écart par circuit (σ 0,25 K, 25 s) agissent sur kT/q. Le NTO est dans un four : sa hauteur ne bouge presque pas.
- **Différences entre circuits** : chaque résistance, capacité ou transistor significatif est tiré dans sa tolérance par le numéro **UNIT**. Deux VCFQ ne sont pas identiques ; l'unité 0 a ses valeurs nominales. Les presets ne changent pas l'unité.
- **Bruit par circuit** : densité calculée par étage, ajoutée là où elle naît, donc filtrée et amplifiée par la suite du patch. Les comparateurs ont un bruit de seuil : c'est la gigue des cycles.
- **Charge des sorties** : 330 Ω (3,3 kΩ pour CYCLE, HOT et SQUARE) contre la résistance de chaque entrée branchée.
- **Jacks flottants** : les bananes n'ont pas de contact de repos. Brancher 0 V sur VC de SQUEEZE ou de ODD réduit le gain par rapport à un jack vide, comme sur le circuit.

Le chaos vient des boucles. Deux rendus de la même unité sont identiques ; changer un câble de 10⁻⁶ ne
change rien à faible gain et tout à gain élevé (mesuré dans `04-validation.md`).

## Registre des hypothèses

| Code | Hypothèse | Pourquoi |
|---|---|---|
| H-CEL-1 | Cellule de gain de VCFQ, VCA et UAP = celle du dessin 107A ; asymétrie résiduelle d'environ 1 % | schéma 108 non public |
| H-VCF-1 | Amortissement résiduel du VCFQ = 0,0025 (Q maximal ≈ 400) et aucune régénération due aux retards | Avec la cellule 107A, ngspice auto-oscille à Q très élevé. Le catalogue dit que le filtre n'oscille que s'il est patché pour cela : nous suivons le catalogue |
| H-VCF-2 | Le cadran FREQ couvre 10 octaves ; la bascule injecte 4,5 V jusqu'à LOW = −2,9 V | lecture du schéma, non mesurée. Au-dessus de 1,2 kHz environ, l'impulsion dure plus d'une demi-période et le ping est plus fort |
| H-NTO-1 | Temps de remise à zéro 1,2 µs | dépend d'un transistor non spécifié |
| H-NTO-2 | Course de WAVE −4,5 à +4,5 V au nœud de mise en forme | valeurs de panneau absentes |
| H-NTO-3 | Sinus sans trimmer : environ 5,6 % de distorsion | valeurs du dessin ; pas de mesure publiée |
| H-SSG-1 | Ouverture de SAMPLE 1 ms ±15 % | valeur estimée sur le schéma |
| H-NOI-1 | Bruit blanc 1,2 V efficaces | niveau absent du schéma |
| H-RND-1 | Le RVG est un SSG patché en interne | principe du catalogue, pas de schéma |
| H-RNG-1 | Anneau réglé au minimum de porteuse vers 1,5 V | réglage par l'utilisateur |
| H-PRC-1 | PROCESSOR : ampli de classe 741 (0,5 V/µs) | type non spécifié |
| H-KEY-1 | Un Slope ou un Transient déclenché par GATE ou TRIG du clavier repart de son niveau courant, même pendant sa descente | écart volontaire : la bascule du circuit ignore tout déclenchement avant la fin de la descente, ce qui avalerait les notes d'une phrase rapide. Tout autre déclenchement garde ce comportement (diviseur) |
| H-PAT-1 | Plusieurs câbles dans une entrée s'additionnent, et chaque câble a un atténuverteur | écart volontaire : sur l'appareil, deux sorties reliées se court-circuitent |
| H-PAT-2 | Charge résistive statique, fixée au branchement | pas de résolution nodale entre modules |

## Non modélisé

- Interactions par l'alimentation : nous n'avons trouvé aucune source les documentant comme audibles.
- Diaphonie entre câbles et entre circuits d'un même panneau.
- Vieillissement, effet Early, capacités de jonction variables.
- Comportement des entrées au-delà des rails, protections et verrouillages des CA3080 et LM3900.
