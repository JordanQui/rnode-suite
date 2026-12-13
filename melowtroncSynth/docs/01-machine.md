# La machine et son modèle

## Sources

- *Mellotron Model 400 Owner's Manual* et document de maintenance *Mellotron USA / Sound Sales*, consultés sur outofphase.fr. Les PDF ne sont pas dans le dépôt.
- Les notes d'entretien du même site, pour le ralentissement du moteur à partir de 6 ou 7 notes.
- Échantillons : VSCO 2 Community Edition et VCSL (Versilian Studios), CC0.

Aucune machine réelle n'a été mesurée, et aucun enregistrement de Mellotron n'a servi à régler le modèle.

## Ce que disent les documents

| Sujet | Donnée |
|---|---|
| Clavier | 35 touches, Sol à Fa (ici G2 à F5, notes MIDI 43 à 77) |
| Bande | 3/8", trois pistes, 7,5 ips, variable de ±15 %, environ 8 s |
| Cabestan | commun aux 35 touches, 182 tr/min au centre, soit 3,03 Hz |
| Têtes | 35 têtes de 3 mH en série |
| Réponse | 50 Hz – 12 kHz ±3 dB, « NARTB modifié » ; l'égalisation est complétée par le réglage de tonalité |
| Moteur | asservissement CMC-10, puis SMS-2 ; trop de gain le fait pomper |
| Sortie | 3 V sur 5 k, pédale d'expression après l'ampli de ligne |

## Le modèle, dans l'ordre du signal

1. **Bande** (`dsp/Tape.h`). Les enregistrements sont lus à 32 kHz par un sinus cardinal fenêtré de 8 points, à la vitesse du cabestan. La hauteur, la durée et la couleur bougent donc ensemble. L'enregistrement passe par la courbe de la bande : préaccentuation, courbe sans hystérésis (la polarisation HF l'efface), désaccentuation.
2. **Touche**. Le galet entraîne la bande, qui met quelques millisecondes à prendre sa vitesse. Le patin la plaque sur la tête : le niveau monte et la perte d'espacement, exp(−2πdf/v), diminue. Au relâchement, un ressort rembobine.
3. **Cabestan**. Asservissement du second ordre, chargé par les touches tenues, d'autant plus que leurs bandes sont avancées. Pleurage à un tour et deux tours, dérive lente, scintillement du moteur. Chaque touche y ajoute celui de son galet.
4. **Têtes**. Dérivée du flux enregistré selon la courbe NARTB (3180 µs, 50 µs). Entre deux pistes, la tête en lit deux, chacune en proportion de ce qu'elle couvre.
5. **Préampli WME 290 LNP**. Modèle à cinq états tiré du schéma. L'égaliseur est dans la contre-réaction, et la boucle qui tient le point de repos passe par les gros condensateurs. Poussé loin, il écrête, puis se bloque un instant après un passage fort.
6. **Volume et tonalité**, puis **ampli de ligne WME 289 LAB**, gain 3,85, écrêtage à +14,1 / −11,3 V.
7. **Ajouts** : pédale d'expression, distortion de l'Evolver, niveau, genou de sortie à −2 dBFS, les mêmes que dans la suite.

## Hypothèses

Les documents ne donnent pas ces valeurs. Elles sont choisies, et non mesurées.

| | Hypothèse |
|---|---|
| H-1 | Chute de vitesse : SMS-2, 0,035 % par touche ; CMC-10, 0,11 % par touche jusqu'à 6, puis 0,75 % et plus. Asservissement à 3,2 Hz amorti, et à 1,7 Hz peu amorti |
| H-2 | Espacement bande-tête : 1 µm patin plaqué, jusqu'à 25 µm touche à peine enfoncée |
| H-3 | Pistes espacées de 3,175 mm, tête lisant 2,5 mm de large |
| H-4 | 3 % d'harmonique 3 à +9 dB au-dessus du niveau nominal ; préaccentuation d'enregistrement de +9 dB au-dessus de 3 kHz |
| H-5 | 0,24 mV crête par tête à 1 kHz, au niveau nominal |
| H-6 | Courbes des potentiomètres de volume et de tonalité : logarithmiques |
| H-7 | Quantités de pleurage et de scintillement, et vitesse du moteur (23,7 Hz) |
| H-8 | Écarts entre touches (**Wear**) : à 100 %, ±4 dB, ±14 cents, jusqu'à 4 µm et 18 ms. Tirés une fois pour toutes |
| H-9 | Transistors : modèles SPICE génériques, les types d'origine n'ayant pas de modèle publié |
| H-10 | Rembobinage : 8 s de bande en 0,7 s environ |

En MPE, chaque note a sa vitesse de bande, sa position de tête et son VCA. La machine n'a qu'un cabestan et qu'un bloc de têtes : c'est un ajout.

Le réglage Head Gain n'existe pas sur la machine. À 0 dB, le préampli reçoit H-5. Il est à +12 dB par défaut, choix de goût : un gros accord approche alors de l'écrêtage.

## Non modélisé

La bosse des têtes dans le grave, la diaphonie entre pistes, les décrochages de la bande, l'affaissement de l'alimentation, le bruit mécanique du clavier et du rembobinage (« zip »), l'usure des têtes, l'inductance des 35 têtes face à l'entrée du préampli.
