# 07 — Analyse du 266 (Source of Uncertainty)

## Sources et périmètre

Le modèle suit les cinq feuilles du **266C 5U v1.1** : Noise & FRV, QRV, SRV, Sample & Hold et Voltage Controlled Integrator. Les copies annotées par D. Brown sont accessibles depuis [ModularSynthesis, 266 Source of Uncertainty](https://www.modularsynthesis.com/roman/buchla266/266sou.htm). Les valeurs noires ou grises du dessin sont retenues ; les changements rouges (plages 5 V, protections CMOS, pondération QRV, impulsion S&H raccourcie et chemin continu de l'intégrateur) ne sont pas appliqués. Les schémas tiers ne sont pas redistribués ici.

Le modèle est dans `src/dsp/Sou266.h`. Une instance appartient à chaque voix Boucla ; le matériel n'avait qu'un module commun. Les potentiomètres sont représentés par une tension de curseur de **0 à 15 V**. Le schéma ne donne pas explicitement cette échelle : c'est une hypothèse fondée sur les résistances d'entrée et les graduations du panneau. Les sorties de bruit conservent leurs tensions de circuit ; la matrice normalise les sources, sans modifier le modèle.

## Bruit et triangle bruité

- **MM5837** : registre de 17 bits, rétroaction sur les étages 14 et 17, période 131 071 pas. L'horloge par défaut est 198,8 kHz, et les niveaux 4,0 / 13,5 V. Ces valeurs proviennent de l'implémentation et des mesures citées dans [MAME, `mm5837.h`](https://github.com/mamedev/mame/blob/master/src/devices/sound/mm5837.h) ; elles peuvent varier d'une puce à l'autre.
- **IC1A** : C22 1 µF, R69 39 kΩ, C24 2 nF, R76 10 kΩ, R70 4,7 kΩ, R73 12 kΩ, C26 100 pF et C20 10 nF. Sa sortie est la prise `+3 dB/oct`.
- **IC1B** : C27 1 µF, R83 27 kΩ, R74 470 kΩ et C25 10 nF. Sa sortie est la prise `−3 dB/oct`.
- **IC1C** : sommation de la sortie IC1A par R67 220 kΩ, de la sortie IC1B par R75 470 kΩ et par R84 100 kΩ / C28 22 nF ; contre-réaction R68 47 kΩ / C21 470 pF, C23 220 pF et R78 180 kΩ. La prise du dessin est étiquetée `flat`.
- **Triangle** : IC1D amplifie la voie lente ; IC3C intègre par R72 150 kΩ, R80 120 kΩ et C19 47 nF ; IC3D bascule aux seuils fixés par R81, R86, R88 et R91. Le modèle sans bruit donne 6,88 ms et 0,29–8,80 V, contre 6,87 ms et les mêmes bornes dans SPICE.

Le réseau linéaire de bruit est un système de neuf états. Son exponentielle matricielle est calculée lors de `setup()` ; chaque pas d'horloge est exact pour une entrée MM5837 constante. Les sorties sont lues par interpolation Hermite entre les pas de la puce. Le triangle est intégré sur cette même grille, avec pente de sortie limitée pour IC3D.

**Écart ouvert au panneau :** de 125 Hz à 8 kHz, la puissance par octave donne +3,01 dB pour IC1A, −3,01 dB pour IC1B et **−2,88 dB pour IC1C**, alors que cette dernière prise est marquée `flat`. Le modèle reproduit la topologie et les valeurs du dessin ; aucune égalisation artificielle n'est ajoutée. Il faut une mesure d'un module réel ou une clarification de la définition historique de cette étiquette avant de corriger ce point. Le test vérifie les pentes calculées du circuit et consigne explicitement la divergence.

## Tensions fluctuantes (deux voies)

IC4C transforme le bouton et la CV en courant pour les LED VTL5C3 et VTL5C3/2. Le réseau R93 150 kΩ, R90 100 kΩ, R92 33 kΩ, R95 3,3 kΩ, R94 1 kΩ et Z1 3,9 V est résolu en tenant compte de la butée de l'amplificateur. V1 commande le NE556 : R97 10 MΩ en parallèle avec la cellule, R100 4,7 kΩ et C52 2,2 µF. Les fronts sont localisés à l'intérieur de l'échantillon hôte. C33 910 pF et R111 1 MΩ créent l'impulsion d'échantillonnage du CD4016 ; C36 1 µF conserve le triangle. IC4D applique le gain 1,33.

V2/2 commande le filtre : deux cellules avec R98/R99 10 MΩ, C31/C32 10 µF, R106 22 MΩ et C37 1 µF, suivis du LF356 et de D6. Le filtre est résolu en trois états par trapèze implicite. La référence ngspice donne **0,3 mV d'écart maximal** sur un échelon de 10 V. Dans la netlist SPICE, les mégohms sont écrits `Meg` : `M` seul signifie milli pour ngspice. Le LF356 est ramené à son gain fermé de 1,001 dans cette référence ; sa bande passante n'est pas modélisée.

**Écart ouvert au panneau :** avec les valeurs d'origine et le modèle VTL5C3/2, le bouton parcourt environ **0,125 à 12,6 échantillonnages/s** (4,35/s au centre, 1,35 mA de LED en butée). Le panneau annonce 0,05 à 50/s. Aucun paramètre n'est ajusté pour atteindre artificiellement cette plage. Une mesure de la résistance de V1 et du NE556 sur un module réel est nécessaire.

## Tensions quantifiées

Le CD4006 forme une boucle de 17 bits, de période **2¹⁷ − 1**, cadencée sur le front descendant du comparateur d'entrée. Les six prises de registre alimentent deux réseaux flottants : résistances R11/R18/R26/R33/R39/R47 pour `2^n`, et R16/R21/R28/R35/R41/R49 pour `n+1`. Les seuils de contrôle sont issus de la chaîne R10/R17/R25/R31/R38/R46, de −0,09 à −5,61 V. Le solveur inclut la résistance de sortie CMOS et celle des CD4016. Le CV permet d'atteindre n = 6 lorsque le bouton seul, limité à 15 V dans l'hypothèse retenue, n'y suffit pas.

Les **paliers nominaux** sont 2, 4, 8, 16, 32, 64 sur `2^n` et 2, 3, 4, 5, 6, 7 sur `n+1`. Le réseau partagé charge légèrement les sorties et crée de petites sous-variations. Le test regroupe donc les tensions à 50 mV plutôt que de compter chaque valeur numérique distincte. [Les mesures de montage de D. Brown](https://www.modularsynthesis.com/roman/buchla266/266sou_pcb2.htm) indiquent également que les CMOS ne descendent pas exactement à zéro et que les pas ne suivent pas une échelle musicale.

## Tensions stockées, échantillonneur et intégrateur

- **SRV** : deux CD4015 forment une boucle de 15 bits (période 32 767), cadencée par l'autre front du comparateur. Les étages 1 à 8 alimentent la sortie à distribution régulière par R84–R91. Les quinze étages alimentent IC13A par R69–R83 ; la commande de probabilité agit par IC13D, puis IC13B/IC13C et le pont D8–D11 replient la distribution. Le repliement est à 0,4 mV de SPICE.
- **S&H** : le comparateur IC4C, la bascule CD4013 et un monostable répartissent les impulsions entre deux LF398. R4 1 MΩ et C1 10 nF donnent **6,93 ms** de suivi par impulsion. Les deux sorties conservées, ainsi que l'une des deux impulsions, sont accessibles dans le modèle.
- **Intégrateur** : CA3080 avec entrée et retour divisés par 11, LF356 et C19 1 µF. La polarisation exponentielle de Q4/Q5 est bornée par le courant de queue. Le trimmer est étalonné pour **1 V/s** en butée haute, à CV nulle ; l'équation tient compte de cette borne, ce qui donne exactement 1 V/s dans le test. Le cœur est à 4,3 mV de SPICE. Le dessin original n'ajoute pas le chemin continu proposé en rouge.

## Intégration dans la voix et limites

`VoicePanel::sou` règle les deux vitesses FRV, la quantification, la probabilité, l'intégration et les trois choix d'horloge. Les horloges QRV, SRV et S&H peuvent prendre **Off, Key, FG 1–4, FRV 1–2**. La voie `Key` envoie l'impulsion clavier 10 V ; un front FRV est transmis au pas hôte suivant. La matrice fournit les CV des FRV, du QRV, du SRV, l'entrée du S&H, et l'entrée et la vitesse de l'intégrateur. Elle expose les deux FRV, les deux QRV, les deux SRV, les deux S&H, l'intégrateur et les quatre signaux de bruit/triangle. Une destination `292 Audio In` somme un signal, notamment le bruit, à la sortie du 259 **avant** le chemin audio du 292C.

Les seuils logiques des CMOS, leur résistance de sortie, les niveaux précis du MM5837 et la plage de curseur des potentiomètres restent des hypothèses ou des valeurs typiques. Le 266 n'a pas encore été comparé directement à un module physique. Les tests comparent les cinq sous-circuits de référence à ngspice, leurs périodes de registre et leurs comportements, puis vérifient le routage QRV et l'injection audio dans une voix complète.
