# Résultats de validation (généré par `boucla_validate`)

Ne pas éditer à la main : relancer `./build/boucla_validate` après chaque changement de modèle.

## Vactrol VTL5C3/2 (modèle physique)

| | Test | Détail |
|---|---|---|
| OK | courbe statique R(I_LED) vs fiche (fit Parker) | erreur max 1.25 dB ; 0.5mA:144241/146020 1.0mA:63463/56037 2.0mA:25343/21940 5.0mA:6707/6904 10.0mA:2909/3322 20.0mA:1877/1964 40.0mA:1617/1450  |
| OK | attaque plus rapide à fort courant (63 % de G finale) | 10 mA : 4.26 ms ; 40 mA : 0.65 ms (fiche VTL5C3 : 2,5 ms typ. ; Parker : ~12 ms pour la /2) |
| OK | relâchement jusqu'à 100 kΩ | après 1 s à 10 mA : 47.0 ms (fiche VTL5C3 : 35 ms max ; mesures Najnudel /2 : ~50 ms) |
| OK | mémoire : relâchement plus lent après forte excitation | 5 ms à 10 mA : 41.5 ms ; 1 s à 10 mA : 47.0 ms ; 1 s à 40 mA : 68.5 ms |
| OK | frappe isolée vs rafale (8 × 3 ms à 10 mA, 60 ms) | R min : 5548 Ω vs 5535 Ω ; retour à 100 kΩ : 38.5 ms vs 38.5 ms |

## 292C : chemin de commande (CV → courant LED) vs SPICE

| | Test | Détail |
|---|---|---|
| OK | I_LED(Vcv), offset 0.0 | écart max 0.00962 µA (rel. 0.0012 %), Newton 3.1 it./appel, 0 échecs |
| OK | I_LED(Vcv), offset 0.5 | écart max 0.00946 µA (rel. 0.0011 %), Newton 3.4 it./appel, 0 échecs |
| OK | I_LED(Vcv), offset 1.0 | écart max 0.0096 µA (rel. 0.0012 %), Newton 3.2 it./appel, 0 échecs |

Courant LED maximal (op-amp 9 en butée, charge TL082) : 10.68 mA. Parker & D'Angelo bornent à 40 mA (ampli op idéal).

## 292C : chemin audio (réponse en fréquence) vs SPICE AC

Résistances des cellules figées, entrée sinus, mesure du gain et de la phase en régime établi. Erreur max sur 20 Hz – 20 kHz, par facteur de suréchantillonnage (base 96 kHz).

| | Test | Détail |
|---|---|---|
| OK | réponse fréquentielle x1 (seuil 3.50 dB) | |Δgain| max 2.919 dB, |Δphase| max 8.95° (pire : lopass Rf=10k f=20000 Hz) |
| OK | réponse fréquentielle x2 (seuil 1.00 dB) | |Δgain| max 0.676 dB, |Δphase| max 2.38° (pire : lopass Rf=10k f=20000 Hz) |
| OK | réponse fréquentielle x4 (seuil 0.25 dB) | |Δgain| max 0.166 dB, |Δphase| max 0.88° (pire : lopass Rf=10k f=20000 Hz) |

## 259 Timbre : fonction de transfert statique vs SPICE DC

| | Test | Détail |
|---|---|---|
| OK | tensions des 5 cellules de repli | écart max 0.0822 mV sur Vin ∈ [-10, 10] V |
| OK | sortie complète (limiteur inclus) | écart max 1.53 mV (à Vin = -4.05 V) |

## 259 Timbre : régime transitoire vs SPICE (amplis op dynamiques)

Sinus d'entrée, 10 périodes d'établissement puis 2 périodes comparées. Erreur RMS relative à la valeur RMS de la sortie SPICE. Le modèle statique (Studio/Ultra) ignore la bande passante des CA3160 : son écart mesure cette approximation.

| | Test | Détail |
|---|---|---|
| OK | f0 = 100 Hz, A = 5 V, statique+ADAA x4 (seuil 10 %) | erreur RMS 0.667 % de la sortie SPICE (8.3 mV RMS sur 1251 mV RMS) |
| OK | f0 = 100 Hz, A = 5 V, statique+ADAA x16 (seuil 10 %) | erreur RMS 0.664 % de la sortie SPICE (8.3 mV RMS sur 1251 mV RMS) |
| OK | f0 = 100 Hz, A = 5 V, dynamique x16 (seuil 3 %) | erreur RMS 0.735 % de la sortie SPICE (9.2 mV RMS sur 1251 mV RMS) |
| OK | f0 = 1000 Hz, A = 5 V, statique+ADAA x4 (seuil 10 %) | erreur RMS 8.260 % de la sortie SPICE (16.5 mV RMS sur 200 mV RMS) |
| OK | f0 = 1000 Hz, A = 5 V, statique+ADAA x16 (seuil 10 %) | erreur RMS 8.102 % de la sortie SPICE (16.2 mV RMS sur 200 mV RMS) |
| OK | f0 = 1000 Hz, A = 5 V, dynamique x16 (seuil 3 %) | erreur RMS 2.556 % de la sortie SPICE (5.1 mV RMS sur 200 mV RMS) |
| OK | f0 = 1000 Hz, A = 9 V, statique+ADAA x4 (seuil 10 %) | erreur RMS 3.436 % de la sortie SPICE (15.2 mV RMS sur 441 mV RMS) |
| OK | f0 = 1000 Hz, A = 9 V, statique+ADAA x16 (seuil 10 %) | erreur RMS 3.374 % de la sortie SPICE (14.9 mV RMS sur 441 mV RMS) |
| OK | f0 = 1000 Hz, A = 9 V, dynamique x16 (seuil 3 %) | erreur RMS 1.042 % de la sortie SPICE (4.6 mV RMS sur 441 mV RMS) |

## Aliasing du repliement (259 Timbre)

Sinus pur dans le folder (A = 5 V), sortie ramenée à 96 kHz par la cascade de demi-bandes. Rapport signal / aliasing (puissance des harmoniques vs reste du spectre sous 20 kHz).

| f0 | trivial x1 | ADAA x1 | ADAA x2 | ADAA x4 | ADAA x8 | dynamique x16 | dynamique x32 |
|---|---|---|---|---|---|---|---|
| 524 Hz | 45.2 dB | 69.3 dB | 88.1 dB | 106.3 dB | 124.9 dB | 107.5 dB | 109.2 dB |
| 1245 Hz | 27.8 dB | 50.2 dB | 69.1 dB | 87.9 dB | 107.0 dB | 74.9 dB | 89.4 dB |
| 2490 Hz | 5.1 dB | 32.7 dB | 54.5 dB | 72.3 dB | 91.1 dB | 54.9 dB | 71.3 dB |
| 4978 Hz | 1.3 dB | 25.2 dB | 34.3 dB | 53.2 dB | 73.0 dB | 50.0 dB | 53.2 dB |

## 259 : cœur d'oscillateur

| | Test | Détail |
|---|---|---|
| OK | fréquence vs demande (retard comparateur 200 ns) | 27.5 Hz → 27.499 Hz (-0.04 cents ; théorie td : 27.499) ; 440.0 Hz → 439.845 Hz (-0.61 cents ; théorie td : 439.845) ; 2000.0 Hz → 1996.805 Hz (-2.77 cents ; théorie td : 1996.805) ; 9800.0 Hz → 9723.767 Hz (-13.52 cents ; théorie td : 9723.766) ;  |

Rapport signal / aliasing sous 20 kHz (méthode du paragraphe précédent).

| f0 | triangle polyBLAMP x1 | carré polyBLEP x1 | carré polyBLEP x4 |
|---|---|---|---|
| 1245 Hz | 96.2 dB | 60.3 dB | 96.6 dB |
| 4978 Hz | 82.4 dB | 56.9 dB | 90.7 dB |

## 258C : double oscillateur (cœur et formes provisoires)

| | Test | Détail |
|---|---|---|
| OK | 258C : convertisseur exponentiel, +1,2 V donne une octave | 109 → 220 cycles/s |
| OK | 258C : entrée FM couplée en alternatif, retour après un palier continu | résidu après 1 s à +5 V : 0.0079 V |
| OK | 258C : deux voies indépendantes et sortie sine→square bornée | excursion -5.00 à 5.00 V |

## 292C complet : frappes isolées vs rapprochées

Impulsion de 1 ms à 10 V sur l'entrée CV, offset 0, mode Both, sinus 220 Hz à 5 V crête en entrée. Enveloppe RMS sur fenêtres de 10 ms ; temps mesurés depuis la dernière frappe jusqu'à -20 / -40 dB de la crête de l'enveloppe.

| | Test | Détail |
|---|---|---|
| OK | rafale de 8 frappes (80 ms) vs frappe isolée : décroissance plus longue (mémoire du vactrol) | RMS crête 3.57 V vs 3.56 V ; -20 dB : 915 ms vs 925 ms ; -40 dB : > 4 s vs > 4 s |

## Matrice de modulation et voix

| | Test | Détail |
|---|---|---|
| OK | CC2 breath (MSB + LSB CC34) et CC4 foot | breath = 0.503937, foot = 0.992248 |
| OK | breath → timbre, foot → symmetry, rampe par échantillon | timbre 5.000 V (attendu 5), symmetry -2.500 V (attendu -2,5), pas max 0.0781 V par échantillon |
| OK | slot audio-rate (MO → PO lin FM) vs slot à cadence de contrôle (MO → 292 offset) | excursion dans un bloc : 2.000 ; slots audio : 1 |
| OK | modulation de la quantité d'un slot (slot 1 → quantité du slot 2) | timbre = 10.000 V (attendu 10) |
| OK | voix complète (gate → 292C, breath → timbre, MO → FM linéaire audio-rate) | crête 6.56 V, latence du décimateur 35.2 échantillons, voix libérée |
| OK | 266 branché : horloge clavier QRV/SRV/S&H et bruit vers l'entrée audio du 292C | QRV 82210 → 164421 ; écart audio cumulé 251.469 V |
| OK | 266 : horloge FRV 1 vers QRV, choix Off coupe l'horloge | QRV sur FRV 1 : 93470 ; QRV sur Off : 243124 |
| OK | 266 déconnecté : le réseau aléatoire et les registres sont bypassés | registre QRV 31456 → 31456 |

## 281 : générateur de fonctions

| | Test | Détail |
|---|---|---|
| OK | cœur intégrateur CA3080 + IC1a vs SPICE, 100 µA, 96 kHz | erreur RMS 1.4 mV, max 3 mV (sommet SPICE 10,2128 V) |
| OK | cœur intégrateur CA3080 + IC1a vs SPICE, 1 mA, 96 kHz | erreur RMS 5.1 mV, max 20 mV (sommet SPICE 10,2128 V) |
| OK | loi de temps : réglage 10 s en butée (étalonnage du trimmer) | bouton max : 10.01 s ; mi-course : 105.4 ms ; min : 1.67 ms ; mi-course + 1 V CV : ×1.84 |
| OK | transient : attaque, décroissance, impulsion de fin | sommet 10.104 V ; impulsion 15.9 V, 125 µs à mi-hauteur (mesure sur module réel : +15 V, ~150 µs) |
| OK | sustain : maintien au sommet tant que le gate est haut, puis décroissance | maintien 10.2128 V (théorie 10,2128 V), fin 0.000 V |
| OK | transient : impulsions 15/7,5 V maintenues (défaut connu, seuil 7,27 V), 10/5 V correctes | après 0,5 s de gate : 10.21 V (15/7,5) ; 0.00 V (10/5) |
| OK | cycle : auto-oscillation | boutons au minimum : 319 Hz (un module V2 mesuré : ~160 Hz) ; à 20 % : 62.38 Hz |

## 266 : source d'incertitude

| | Test | Détail |
|---|---|---|
| OK | bruit : réseau spectral (IC1A–C) vs SPICE, réponse à un front de la MM5837 | écart max / crête : blanc 2.6e-05, -3 dB/oct 3.0e-05, plat 3.1e-05 (discrétisation exacte à l'horloge) |
| OK | bruit : séquence MM5837 de 2^17 - 1 pas (0,66 s à 198,8 kHz) | période 131071 pas = 0.659 s |
| OK | bruit : pentes du circuit d'origine (sortie « flat » divergente du panneau) | « +3 dB/oct » +3.01 dB/oct ; « flat » -2.88 (annoncé 0) ; « -3 dB/oct » -3.01 |
| OK | triangle bruité (IC3C / IC3D) sans bruit vs SPICE | période 6.881 ms (SPICE 6.870) ; excursion 0.29 – 8.80 V (SPICE 0.29 – 8.80 V) |
| OK | FRV : filtre de lissage (Sallen-Key à cellules, C31 + C32 amorcés) vs SPICE | écart max 0.3 mV sur un échelon de 10 V (dépassement SPICE 9.99 V) |
| OK | FRV : cadence du NE556 avec les valeurs d'origine | bouton à 0 : 0.125 /s ; à mi-course : 4.35 /s ; au maximum : 12.6 /s (LED 1.35 mA ; panneau : 0,05–50/s) |
| OK | QRV : registre CD4006 (2^17 - 1), 2^n et n + 1 niveaux pour n = 1..6 | période 131071 ; seuils de quantification -0.09 / -1.47 / -2.85 / -4.23 / -5.61 V ; n=1 : 2 / 2 niveaux ; n=2 : 4 / 3 niveaux ; n=3 : 8 / 4 niveaux ; n=4 : 16 / 5 niveaux ; n=5 : 32 / 6 niveaux ; n=6 : 64 / 7 niveaux |
| OK | SRV : registre CD4015 bouclé sur 15 étages (2^15 - 1) | période 32767 |
| OK | SRV2 : repliement (pont de diodes IC13B, somme IC13C, D6/D7) vs SPICE | écart max 0.40 mV sur -14..+14 V ; sortie 5.000 V pour 0 V |
| OK | SRV2 : la probabilité déplace la moyenne (bas → haut), SRV1 indépendant | moyenne SRV2 : 2.37 V (bouton 0) ; 3.77 V (mi-course) ; 7.65 V (max) ; moyenne SRV1 5.00 V |
| OK | S&H : deux LF398 échantillonnés à tour de rôle, suivi pendant le monostable | durée de suivi 6.94 ms par impulsion (R4 1M · C1 10 nF · ln 2 = 6,93 ms) |
| OK | intégrateur : CA3080 + LF356 / C19 vs SPICE (Iabc 10 µA) | écart max 4.3 mV (pente 10 V/s, approche finale exponentielle) |
| OK | intégrateur : pente étalonnée 1 V/s bouton au maximum (procédure documentée) | bouton max : 1.000 V/s (10 V en 10.0 s) ; bouton à 0 : 764 V/s (10 V en 13.1 ms) — panneau « .01 … 10 » |

## Coût CPU du banc 259 + 292C seul (96 kHz, sans bypass de voix)

| Mode | Suréch. | Cellules | µs par seconde audio | % d'un cœur à 96 kHz |
|---|---|---|---|---|
| Studio | x4 | statiques + ADAA | 344989 | 34.5 % |
| Ultra | x8 | statiques + ADAA | 627287 | 62.7 % |
| Reference | x32 | dynamiques | 2641090 | 264.1 % |

---
55 tests réussis, 0 échecs.
