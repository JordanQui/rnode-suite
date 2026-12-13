# 1. Recherche : schémas, révisions, sources

Les schémas et notices cités ici sont des documents tiers : ils ne sont **pas** copiés dans le dépôt (dépôt public). On donne les URL et ce qu'on en a tiré.

## Révisions retenues

| Module | Révision modélisée | Pourquoi |
|---|---|---|
| 292 Quad Lopass Gate | **292C**, dessin B2920C (25/09/1977) | Révision la plus documentée (schéma lisible, liste de pièces). C'est aussi celle étudiée par Parker & D'Angelo. |
| 259 Programmable Complex Waveform Generator | **259a**, dessins B2590-1A (oscillateur de modulation), B2590-2A (oscillateur principal), B2590-3A (symmetry + timbre), B2590-4A (order, AM, FM), rév. 11/78 | Les quatre planches couvrent tout le module. Esqueda et al. ont étudié la même planche B2590-3A. |
| 281A | Dessin original annoté par D. Brown | Quatre sections identiques, analyse dans `docs/06-analyse-281.md`. |
| 266C 5U v1.1 | Cinq feuilles annotées par D. Brown (2013) | Bruit et FRV, QRV, SRV, échantillonneur et intégrateur ; valeurs d'origine dans `docs/07-analyse-266.md`. |

## Divergences entre sources, et comment on les tranche

Règle : **le dessin d'origine gagne** sur les articles, qui arrondissent souvent les valeurs.

| Point | Article | Dessin | Retenu |
|---|---|---|---|
| 292C, C5 / R26 / R16 | 1 nF / 5 MΩ / 5 kΩ (Parker & D'Angelo) | 910 pF / 4,7 MΩ / 10 kΩ | dessin |
| 292C, courant LED max | 40 mA (ampli op idéal) | TL082 en butée chargé par R11 470 Ω + LED | **10,7 mA** calculé (et validé SPICE) |
| 259, réseau timbre | 5 cellules + sommateurs (Esqueda) | idem **+** liaison 10 µF de V7, branche C22A/R220A, limiteur pont de diodes + zener, C84 | dessin complet |
| VTL5C3/2, loi de couplage optique | f(PD) publiée (Najnudel) | — | inutilisable telle quelle : **ré-identifiée** sur la courbe statique de la fiche (voir 02) |

## Sources

Schémas et documentation des modules :

- 259 : https://www.modularsynthesis.com/roman/buchla259/259cwg.htm et https://modularsynthesis.com/mems/259cwg/259cwg.htm (schémas, étalonnage : 1,2 V/oct, MO ±2 V, notes de réglage), notice « Buchla 259 Description – Buchla Synthesizer User Guide 11-16-1981 » (même site).
- 292C : https://modularsynthesis.com/roman/buchla292c/292qlpg.htm (schéma B2920C, modes, pièces).
- 266 : https://www.modularsynthesis.com/roman/buchla266/266sou.htm (cinq feuilles 266C 5U v1.1 et notes de montage). Les mesures des paliers QRV et les modifications sont décrites sur https://www.modularsynthesis.com/roman/buchla266/266sou_pcb2.htm.
- Planches 2590-x scannées (archive) : http://rubidium.dyndns.org/~magnus/synths/companies/buchla/ (via web.archive.org).
- Analyse du timbre par A. Lanterman (Georgia Tech) : https://lanterman.ece.gatech.edu/?p=29 (balayages timbre / symmetry enregistrés sur un 259 réel : pas encore exploités, voir « validation matérielle » dans 04).

Articles :

- J. Parker, S. D'Angelo, « A Digital Model of the Buchla Lowpass-Gate », DAFx-13 — https://dafx.de/paper-archive/2013/papers/44.dafx2013_submission_56.pdf (MNA du chemin audio, circuit de commande, ajustement R(I) du VTL5C3/2).
- F. Esqueda, H. Pöntynen, V. Välimäki, J. Parker, « Virtual Analog Buchla 259 Wavefolder », DAFx-17 — https://dafx.de/paper-archive/2017/papers/DAFx17_paper_82.pdf (cellules de repli, table 1 des valeurs).
- J. Najnudel et al., DAFx-23 (modèle physique de photorésistance à deux porteurs, SRH / Iverson) — https://www.dafx.de/paper-archive/2023/DAFx23_paper_50.pdf.
- Rapport MUMT618 (McGill) sur le LPG Buchla — https://www.music.mcgill.ca/~gary/courses/projects/618_2018/rohs/MUMT618_Buchla_LPG_Report.pdf.

Fiches techniques :

- VTL5C3 / VTL5C3/2 (PerkinElmer / Excelitas) : https://akizukidenshi.com/goodsaffix/vtl5c3.pdf, https://www.qsl.net/wa1ion/vactrol/vactrol.pdf. Les liens PerkinElmer et Farnell n'ont pas répondu.
- CA3160 (Renesas / Intersil) : https://www.renesas.com/us/en/document/dst/ca3160-datasheet.
- TL082, LM311, 1N5228B, 1N4148 : fiches standard (paramètres reportés dans `spice/run_refs.py` et `src/dsp/Components.h`).

## Ce qui manque (et n'est donc pas inventé)

Ces points n'ont pas de valeur lisible ou publiée. Ils sont modélisés de façon **comportementale** et listés comme tels dans 02 / 03 :

- 259 : courbe exacte du conformateur sinus à JFET (Q9 2N4339 « sélectionné », réseau R146–R151 mal lisible), échelle des index FM/AM (étages V-I des vactrols), seuils exacts des comparateurs, compensation 47 pF des CA3160 (bande passante estimée), type des diodes du pont limiteur (non marqué, 1N4148 supposé).
- 292C : résistance passante de l'interrupteur LF13331 (150 Ω supposés) ; le réseau « remote / offset » complet (C1 / R3 / R4 simplifiés).
- Toutes les tolérances : les dessins donnent la classe (1 %, 5 %), pas la dispersion réelle. On tire des valeurs dans ces classes, de façon reproductible (graine par voix).
