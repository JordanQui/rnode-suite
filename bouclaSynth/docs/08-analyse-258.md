# 258C — état du premier modèle

Le plug-in propose deux oscillateurs 258 dans une même voix, sélectionnables à la place du 259. Ce premier modèle sert à intégrer le module, ses entrées et son interface RNODE. Le façonnage de la forme d'onde n'est pas encore validé contre une référence SPICE du circuit complet.

## Éléments implémentés

- Deux cœurs triangle indépendants, avec suivi du clavier à 1,2 V/octave.
- Deux entrées FM linéaires, avec liaison passe-haut de 4,7 µF et 33 kΩ.
- Réglage de forme d'onde indépendant par oscillateur, de sinus à dent de scie pour A et de sinus à carré pour B. Les extrémités sont des approximations harmoniques et non la résolution du réseau de transistors du 258.
- Mélange des deux oscillateurs avant l'entrée audio du 292C.
- Six sources (triangle, sinus, sortie pour A et B) et quatre destinations (forme et FM pour A et B) dans la matrice.

Le code est dans `src/dsp/Osc258.h`, le branchement dans `src/dsp/Voice.h`. Les tests de `tools/validate.cpp` vérifient le suivi en hauteur, la décroissance de la FM couplée en alternatif et l'amplitude de sortie. Le test du plug-in exerce aussi la chaîne 258 → 292C.

## À approfondir

Le façonnage sinus / dent de scie / carré doit être reconstruit à partir du schéma B2580C et confronté à SPICE ou à des mesures matérielles. Les valeurs de réglage et l'amplitude du modèle provisoire ne constituent donc pas encore une revendication de fidélité au 258C.

Sources de travail : [schéma B2580C](https://synthfool.com/docs/Buchla/Buchla_200/258/Buchla_2580_1.jpg) et [présentation du 258](https://www.memsproject.info/258-dual-sine-saw-oscillator).
