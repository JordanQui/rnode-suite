# 2. Analyse du 292C (un canal)

Code : `src/dsp/Lpg292C.h`, `src/dsp/Vactrol.h`, `src/dsp/Components.h`. Référence SPICE : `spice/run_refs.py` (fonctions `lpg_control`, `lpg_audio`).

## Chemin de commande (CV → courant LED)

Ampli op 9 (TL082) monté en sommateur inverseur :

- CV → R6 100 k ∥ (R5 470 k + C2 2 nF) → nœud S (entrée −). La branche R5 / C2 accentue les fronts (≈ 1 ms).
- Offset : potentiomètre 10 k entre +15 V et 0, curseur → R2 150 k → S. Modélisé en Thévenin (résistance du curseur incluse).
- Contre-réaction **à travers la LED** : sortie → R11 470 Ω → cathode LED ; anode = nœud K ; K → R9 33 k + R8 (trimmer 20 k réglé à 10 k) → S.
- K → R10 4,7 k ∥ zener D1 1N5228B (3,9 V) à la masse.

Comportement : sous le coude de la zener, le courant LED vaut ≈ (1 + Rfb / R10) fois le courant d'entrée. Quand K atteint −3,9 V, la boucle s'ouvre, l'ampli part en butée et la LED reçoit d'un coup son courant maximal. Ce maximum est fixé par la butée du TL082 chargé (13,93 V, Rout 320 Ω) et R11 : **10,7 mA**, pas les 40 mA de l'article (ampli idéal).

Résolution : 3 inconnues (V_S, V_K, cathode LED), Newton-Raphson avec jacobien analytique, compagnon trapézoïdal pour C2. Deux protections de convergence, nécessaires et testées :

- limitation de pas façon `pnjlim` sur la LED et la zener, **seulement en conduction** (une jonction bloquée peut bouger librement) ;
- limitation sur l'argument du tanh de l'ampli op (gain 2·10⁵). Un tanh saturé est plat, et sans cette limite Newton se garait sur le mauvais rail au passage LED bloquée → conductrice (bug trouvé par la validation à offset 0,5).

Validation : écart max avec SPICE **0,05 µA** sur −5…15 V pour 3 positions d'offset, 0 échec, 3,1 à 3,4 itérations par appel.

## Chemin audio

- Entrée : liaison 1 µF / 100 k (passe-haut 1,6 Hz), ampli 7 gain 1, ou 2 en mode GATE (R14 = R15 = 15 k).
- Cellule 1 → nœud X (C3 220 pF à la masse ; C4 4,7 nF vers la sortie en mode LOPASS, par l'interrupteur IC2 LF13331).
- Cellule 2 → nœud P (C5 910 pF ∥ R26 4,7 MΩ à la masse ; R16 10 k à la masse en mode GATE), suiveur ampli 8 → sortie.
- MNA sur X et P, compagnons trapézoïdaux, conductances des cellules variables à chaque échantillon. Après un changement de mode (changement de topologie), **un pas d'Euler implicite** évite la résonance numérique du trapèze sur la discontinuité. C4 garde sa charge quand il est déconnecté.

Modes : `Gate` (VCA), `Both` (combiné), `Lowpass`.

Niveaux comparés (cellules à l'équilibre, sinus) : grande ouverte (LED 10,7 mA, 2 × 2,7 kΩ), Gate +2,3 dB, Both/Lowpass 0 dB ; à 0,6 mA (2 × 117 kΩ), Gate −21,6 dB, Lowpass 0 dB à 220 Hz (−19 dB à 2 kHz). En Gate, R16 10 kΩ forme un diviseur avec les cellules ; en Lowpass, seule R26 4,7 MΩ charge le nœud P. Une frappe courte du 281 n'ouvre pas complètement la cellule, d'où un Gate nettement plus discret en jeu : c'est le circuit. Le plug-in ajoute un niveau de mixeur par canal (hors module, voir README) sans compensation automatique par mode.

Validation (cellules figées, sinus, régime établi, 3 modes × 4 valeurs de cellule × 20 Hz…20 kHz) : |Δgain| max 0,17 dB et |Δphase| 0,9° à x4. Le pire cas est à 20 kHz en LOPASS (compression de fréquence du trapèze) : 0,68 dB à x2, 2,9 dB à x1. D'où un suréchantillonnage minimal de x4 en Studio.

## Vactrol VTL5C3/2

Modèle physique de photorésistance à deux porteurs (Najnudel et al., DAFx-23) : densités n (électrons) et p (trous piégés), recombinaison SRH, génération proportionnelle à l'éclairement de la LED. Deux échelles de temps (μ ≈ ms, ν ≈ centaines de ms) : attaque rapide, relâchement lent, **mémoire** (une cellule fortement éclairée longtemps relâche plus lentement).

- Intégration : trapèze implicite, Newton 2×2 avec amortissement de positivité, repli en 8 sous-pas d'Euler implicite si Newton échoue (compteur `fallbacks`).
- **Couplage optique ré-identifié** : la loi f(PD) publiée ne reproduit pas la fiche. On a ajusté g = k·(I / 1 mA)^γ (k = 2,1664·10⁻⁵, γ = 2,0394) et une résistance plancher Rl = 1533 Ω sur la courbe statique R(I) de la fiche (ajustement de Parker : R = 3,464 / I^1,4 + 1136). Erreur max 1,25 dB de 0,5 à 40 mA.
- Résistance de cellule : R = Rd (1 + Rl·G) / (1 + (Rd + Rl)·G), Rd = 10 MΩ (obscurité).
- Dispersion par unité (hypothèses, pas de données de lot) : k log-normal σ = 0,22, paramètres de cellule ±5 %. Les deux cellules d'un même vactrol (VTL5C3/2 = une LED, deux cellules) partagent la LED mais pas leurs paramètres.

Mesures (validation) :

| | Modèle | Référence |
|---|---|---|
| attaque 63 %, 10 mA / 40 mA | 4,3 ms / 0,65 ms | fiche VTL5C3 : 2,5 ms typ. ; Parker : ~12 ms (version /2) |
| relâchement jusqu'à 100 kΩ après 1 s à 10 mA | 47 ms | fiche : 35 ms max ; mesures Najnudel (/2) : ~50 ms |
| mémoire : 5 ms à 10 mA / 1 s à 10 mA / 1 s à 40 mA | 41,5 / 47 / 68,5 ms | effet attendu, non chiffré par la fiche |

## 292C complet

Frappe de 1 ms à 10 V, offset 0, mode Both, sinus 220 Hz 5 V : −20 dB atteint en ≈ 0,9 s, et la rafale de 8 frappes décroît plus lentement que la frappe isolée (mémoire). **À vérifier sur matériel** : la queue longue vient du ν lent du modèle de cellule. Elle est cohérente avec la fiche (relâchement vers les MΩ en secondes), mais aucune mesure publiée d'un 292C ne permet de la confirmer.

## Approximations (liste complète)

| Élément | Statut |
|---|---|
| Topologie commande + audio | dessin B2920C, valeurs du dessin |
| Ampli op 7, 8, 9 | statique : gain fini, tanh sur ±13,93 V, Rout 320 Ω (TL082). Le GBW n'est pas modélisé sur ce module : boucles à gain de bruit faible, effet < 0,1 % en audio. |
| Interrupteur LF13331 | Ron = 150 Ω (supposé) |
| Réseau offset / remote | simplifié (C1, R3, R4 omis) |
| Vactrol | modèle physique publié + couplage ré-identifié + dispersion supposée |
| Tolérances | 5 % / 10 % selon les classes du dessin (tirage reproductible) |
