# 1. Recherche : sources et révisions utilisées

Aucun schéma, PDF ou enregistrement n'est dans le dépôt. Les valeurs de composants qui servent aux
modèles sont dans `src/dsp/Modules.h` et dans nos propres netlists, `spice/run_refs.py`.

| Circuit du plug-in | Révision modélisée | Source | Complétude |
|---|---|---|---|
| SLOPE (DSG), TRANSIENT (DTG) | CGS114 DUSG | adaptation sous licence de Ken Stone (sdiy.info, elby-designs) | valeurs complètes |
| VCM SQUEEZE / ODD / EVEN | CGS113 VCM v1.1 | idem ; section médiane recoupée avec Esqueda et al., *Appl. Sci.* 7/1328, 2017 | complètes |
| VCFQ | CGS112 v1.0 | idem | complètes **sauf la cellule de gain** |
| RESONANT EQ | CGS202 | idem, avec la correction des trois bandes hautes par A. Lanterman (19 déc. 2022) | complètes |
| SMOOTH / STEPPED | CGS92 | idem ; analyse du principe dans « CGS75 – HOW? » de Tim Stinchcombe | complètes |
| RANDOM SOURCE | CGS97 (bruit) + SSG patché en interne | idem ; principe du RVG d'après le catalogue | niveau du bruit absent |
| RING | CGS79, d'après la carte Serge R6 de 1973-75 | idem | complètes |
| COMP, SCHMITT | CGS96, d'après la carte Serge R11 de 1973 | idem | complètes |
| VCA, UAP | CGS101 (VCA) et CGS102 (panoramique à puissance constante) | idem ; loi de commande d'après le catalogue | cellule de gain non publiée |
| NTO | cartes 106B (8/79) et 107A | dessins de guyd2.com ; mesures et annotations de modularsynthesis.com | quelques valeurs de 106B sont des estimations de l'annotateur ; la 107B, incomplète, n'est pas utilisée |
| PROCESSOR, PEAK/TROUGH, MIXER | fonctions du catalogue | catalogue et fiches Serge du début des années 80 | topologie générique |

**Cellule de gain.** Le schéma de la carte CGS108 n'est pas public et son auteur n'en autorise pas la
diffusion : nous ne l'avons pas cherché. La cellule est modélisée d'après celle du VCA de FM dessinée sur
la carte NTO 107A, une cellule log / antilog à paires complémentaires de la même famille.

**Ce que cela signifie.** Les CGS sont des adaptations licenciées, pas les cartes d'origine : des valeurs et
des semi-conducteurs peuvent différer. Le plug-in modélise *ces* révisions ; ce n'est la copie d'aucun panneau
Serge précis. Aucun appareil réel n'a été mesuré pour ce projet.

Ce plug-in n'est ni affilié à Serge Tcherepnin, Random\*Source, Ken Stone, ni approuvé par eux.
