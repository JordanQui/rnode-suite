# 06 — Analyse du 281 (Quad Function Generator)

## Source

- Schéma original « SCH: Quad Function Generator Model 281A », « 1/2 circuit shown ». La copie consultée est annotée à l'encre rouge (modifications de D. Brown, 2024), téléchargée depuis modularsynthesis.com (page « Buchla 281 », fichier `Buchla 281 Final Mods.pdf`). Elle n'est pas redistribuée dans ce dépôt.
- Mesures publiées sur la même page, faites sur un clone (cartes V2) :
  - impulsion de fin à +15 V, environ 150 µs à mi-hauteur ;
  - section A étalonnée à 10 s ;
  - fréquence maximale en cycle « just over 160 Hz », sur une voie dont R9 était passée de 1 kΩ à 910 Ω ;
  - défaut du mode transient avec des déclencheurs 15/7,5 V.
- **Le modèle suit l'encre noire (circuit d'origine).** Les modifications rouges sont listées à la fin, sans être appliquées.

## Topologie d'une section (section A ; B, C et D sont identiques)

### Commande de temps

Attaque et décroissance ont le même circuit. Un commutateur CD4016 sélectionne l'un ou l'autre selon la bascule.

- Potentiomètre de façade R106 10 kΩ, branché entre +15 V et 0 V. R108 47 kΩ relie +15 V au curseur.
- Le curseur passe par R107 49,9 kΩ jusqu'au nœud 17. La prise CV arrive au même nœud par R109 49,9 kΩ. R9 1 kΩ relie le nœud 17 à la masse.
- Le nœud 17 passe ensuite par le CD4016 (Ron) jusqu'à la base du transistor CV (Q1a). La base est reliée à la masse par R8 5,6 kΩ.
- Le réseau est linéaire et résolu exactement (`Fg281::baseVoltage`).

### Convertisseur exponentiel

- Paire PNP AD821. Les émetteurs sont reliés à +15 V par R12 4,7 kΩ.
- Le transistor de référence est polarisé par R13 47 kΩ, le trimmer R14 20 kΩ et R15 680 Ω.
- Son courant est régulé par Q2 (2N4340), D4 (1N5240, zener 10 V) et R11 4,7 MΩ.
- Le collecteur du transistor CV fournit le courant de polarisation du CA3080 (Iabc, par R17) :

  Iabc = I₀ · exp(−Vb / Vt)

  Une tension de commande plus haute donne donc un temps plus long.
- I₀ est fixé par la procédure d'étalonnage documentée : potentiomètre en butée haute et CV à 0 V, une rampe de 0 à 10 V dure 10 s.
- Lorsque le transistor CV demanderait plus que le courant de queue disponible (R12), Q2 se bloque. Le modèle représente cette limite par une saturation douce : Iabc = Ie·Iq / (Ie + Iq). **C'est une approximation comportementale**, déclarée comme telle.

### Intégrateur

- CA3080 (IC4) :
  - entrée + à la masse par R16 680 Ω ;
  - entrée − pilotée par la sortie d'IC1a, à travers le diviseur R19 47 kΩ / R18 680 Ω ;
  - sortie en courant : Iabc · tanh(v / 2Vt), le modèle grand signal du CA3080.
- C1 0,18 µF autour d'IC1b (TL064) : Vint est la sortie de la fonction.

### IC1a, ampli de rampe et de maintien

- Gain inverseur de 47 (R24 10 kΩ, R23 470 kΩ), monté autour d'une référence : la sortie CMOS de la bascule (0 ou 10 V), prise par R21 4,7 kΩ. R22 n'est pas montée.
- On obtient Vamp = 48·L − 47·Vint, saturé à la plage du TL064.
- En attaque, Vamp est saturé : la rampe est linéaire. Au sommet, la boucle asservit Vint à 48 × 10 / 47 = **10,2128 V**. SPICE donne la même valeur, au dixième de millivolt.
- Ce point est maintenu tant que la bascule reste en attaque : c'est le sustain.

### IC1c, fin de décroissance

- L'entrée + reçoit R31 1 MΩ depuis +15 V et R30 49,9 kΩ vers 0 V. Par R29 20 kΩ, elle reçoit aussi un nœud que D3 tire vers la tension de clamp CMOS quand la sortie est haute.
- On en déduit deux seuils :
  - **0,713 V** en descente ;
  - **7,67 V** en montée.

### Impulsion de fin

- C2 0,05 µF relie la sortie d'IC1c au nœud W. W est relié à 0 V par R27 22 kΩ et à −15 V par R28 10 kΩ.
- D2 alimente la sortie d'impulsion et le réenclenchement en mode cycle.
- Le modèle donne une impulsion de **+15,9 V** et **125 µs** à mi-hauteur. La mesure publiée est d'environ +15 V et 150 µs.

### Comparateur de déclenchement IC1d

- Entrée − : 15 V · R3 / (R3 + R4) = **0,673 V**.
- Entrée + : l'entrée de déclenchement à travers R1 47 kΩ (plus R101 100 kΩ en série en mode TRANSIENT), avec R2 15 kΩ vers la masse.
- Seuils d'entrée :
  - **2,78 V** en SUSTAIN ;
  - **7,27 V** en TRANSIENT.
- Conséquence : en TRANSIENT, une porte de 7,5 V (le format 15/7,5 V) reste au-dessus du seuil. La section reste alors maintenue au lieu de redescendre. C'est le défaut documenté par D. Brown, et le modèle le reproduit (test de validation dédié).
- Avec un format 10/5 V, le comportement est correct. **Le clavier de la voix Boucla envoie donc 10 V pendant 1 ms, puis 5 V tant que la touche est tenue.**

### Logique

Bascule en CD4001B, alimentée en 10 V :

- A = NOR(T, B)
- C = NOR(T, Y)
- B = NOR(A, C)

où :

- T est la sortie du comparateur de déclenchement ;
- Y vaut 1 quand la sortie d'IC1a dépasse le seuil CMOS (VDD/2).

B commande l'interrupteur d'attaque et la référence d'IC1a. A commande l'interrupteur de décroissance.

## Mise en œuvre (`src/dsp/Fg281.h`)

- **Partie analogique** : la règle trapézoïdale implicite est appliquée sur Vint, avec un Newton sur la non-linéarité tanh du CA3080 et la saturation d'IC1a. Le calcul se fait à la fréquence hôte : la bande utile reste sous quelques kHz, même en mode cycle au maximum.
- **Comparateurs et logique** : ils sont évalués après chaque pas analogique, avec des comparateurs idéaux et un seuil CMOS fixe. La bascule est itérée jusqu'à stabilité.
- **Différentiateur C2** : modélisé par un compagnon trapézoïdal exact.
- **Tolérances** : R107, R109 et R9 à 1 %, C1 à 5 %. Un résidu de 2 % reste sur l'échelle de temps après l'étalonnage.

| Approximation | Effet | Justification |
|---|---|---|
| Ampli-op TL064 : statique saturé (tanh), sans pente limite dans le modèle C++ | Écart de 1,4 mV RMS (100 µA) et de 5,1 mV RMS (1 mA) avec la référence SPICE, qui utilise le macromodèle dynamique | Le slew-rate de 3,5 V/µs est très supérieur aux 10 V/ms des rampes les plus rapides. |
| Comparateurs et logique instantanés, sans localisation d'événement | Les commutations tombent sur la grille de l'échantillon hôte (20 µs à 48 kHz). En cycle à 300 Hz, cela fait ≤ 0,7 % de jitter de période. | Phase CPU : la localisation des fronts (comme sur le 259) est à ajouter si le mode cycle sert d'oscillateur audio. |
| Limite de courant de queue | Saturation douce, comportementale. | La boucle Q2/D4 n'est pas résolue transistor par transistor. |
| Démarrage du mode cycle | Une impulsion initiale est injectée au passage en CYCLE. | Le circuit réel démarre sur le front d'IC1c à la mise sous tension ou au changement de mode. |

## Validation (voir 05-resultats-validation.md)

- **Cœur intégrateur + IC1a, comparé à ngspice** (macromodèles TL064 dynamiques, CA3080 en tanh) : 1,4 mV RMS à 100 µA, 5,1 mV RMS à 1 mA. Le sommet de 10,2128 V est identique.
- **Loi de temps** :

  | Réglage | Durée de rampe |
  |---|---|
  | Bouton au maximum | 10,01 s (étalonnage) |
  | Bouton à mi-course | 105 ms |
  | Bouton au minimum | 1,67 ms |

  Avec +1 V de CV, la durée est multipliée par 1,84.
- **Transient, sustain, défaut 15/7,5 V** : conformes à l'analyse.
- **Cycle** : les boutons au minimum donnent **319 Hz**. Le clone mesuré par D. Brown monte à environ 160 Hz. **Cet écart est un point ouvert**, à vérifier sur un module réel. Causes candidates, non tranchées :
  - limitation réelle du CA3080 au-delà d'environ 1 mA d'Iabc ;
  - Ron du CD4016 ;
  - étalonnage du trimmer R14 sur le clone ;
  - R9 modifiée sur la voie mesurée.

  Aucun paramètre n'a été ajusté pour forcer la correspondance.

## Intégration dans la voix

- Chaque voix contient quatre sections (A à D), calculées à la fréquence hôte.
- Leurs sorties, divisées par 10,2128 V, sont les sources `Fg1` à `Fg4` de la matrice. Elles sont disponibles en contrôle comme en audio.
- Les destinations `Fg1Attack`…`Fg4Decay` sont les prises CV, en volts.
- Entrée de déclenchement, par section :
  - **Off** ;
  - **Key** : clavier en 10/5 V ;
  - **Previous** : impulsion de fin de la section précédente, A prenant celle de D, ce qui permet les chaînes et la quadrature.
- Patch par défaut :
  - A, en transient sur le clavier, frappe le 292C ;
  - B balaie le timbre du 259.

## Modifications rouges (D. Brown), non appliquées

Ce relevé couvre ce qui est lisible sur la copie annotée. Il pourra devenir une option « 281 modifié » :

- bus de quadrature : « Cut and add 47K » (résistance série sur la ligne commune) ;
- R104 100 kΩ supprimée, remplacée par une diode en série avec 1 MΩ ∥ 10 nF (mise en forme du déclenchement) ;
- R9 passée de 1 kΩ à 910 Ω sur une voie (page web : la voie cessait de fonctionner avec l'attaque au maximum) ;
- variantes d'entrée pour les déclencheurs 15/7,5 V (« Alternative 1 », page web).
