# 4. Resultats de validation

Fichier genere par `serge_validate` (ne pas modifier a la main). Les references sont les simulations ngspice de `spice/run_refs.py`.

## DSG / DTG (carte 114)

| Mesure | Valeur | Limites | |
|---|---|---|---|
| pente de montee, potard 0 V : modele / SPICE | 1.023  | 0.94 .. 1.06 | ok |
| pente de descente, potard 0 V : modele / SPICE | 1.019  | 0.94 .. 1.06 | ok |
| pente de montee, potard 1 V : modele / SPICE | 1.034  | 0.94 .. 1.06 | ok |
| pente de descente, potard 1 V : modele / SPICE | 1.017  | 0.94 .. 1.06 | ok |
| pente de montee, potard 2 V : modele / SPICE | 1.047  | 0.94 .. 1.06 | ok |
| pente de descente, potard 2 V : modele / SPICE | 1.014  | 0.94 .. 1.06 | ok |
| pente de montee, potard 3 V : modele / SPICE | 1.055  | 0.94 .. 1.06 | ok |
| pente de descente, potard 3 V : modele / SPICE | 1.011  | 0.94 .. 1.06 | ok |
| pente de montee, potard 4 V : modele / SPICE | 1.056  | 0.94 .. 1.06 | ok |
| pente de descente, potard 4 V : modele / SPICE | 1.009  | 0.94 .. 1.06 | ok |
| pente de montee, potard 5 V : modele / SPICE | 1.051  | 0.94 .. 1.06 | ok |
| pente de descente, potard 5 V : modele / SPICE | 1.008  | 0.94 .. 1.06 | ok |
| pente de montee, potard 6 V : modele / SPICE | 1.045  | 0.94 .. 1.06 | ok |
| pente de descente, potard 6 V : modele / SPICE | 1.005  | 0.94 .. 1.06 | ok |
| pente de montee, potard 8 V : modele / SPICE | 1.034  | 0.94 .. 1.06 | ok |
| pente de descente, potard 8 V : modele / SPICE | 1.003  | 0.94 .. 1.06 | ok |
| suiveur, dusg_step : erreur efficace | 29.66 mV | 0 .. 60 | ok |
| suiveur, dusg_sine : erreur efficace | 36.15 mV | 0 .. 60 | ok |
| auto-oscillation, potard 0 V : 2782.6 Hz ; 96 k / 1,5 M | 0.9673  | 0.965 .. 1.035 | ok |
| auto-oscillation, potard 0 V : 192 k / 1,5 M | 0.9857  | 0.98 .. 1.02 | ok |
| gigue de periode a 192 k, potard 0 V | 35.73 ppm | 0 .. 3000 | ok |
| auto-oscillation, potard 3 V : 437.7 Hz ; 96 k / 1,5 M | 0.9925  | 0.965 .. 1.035 | ok |
| auto-oscillation, potard 3 V : 192 k / 1,5 M | 0.997  | 0.98 .. 1.02 | ok |
| gigue de periode a 192 k, potard 3 V | 13.56 ppm | 0 .. 3000 | ok |
| auto-oscillation, potard 5 V : 70.5 Hz ; 96 k / 1,5 M | 0.9989  | 0.965 .. 1.035 | ok |
| auto-oscillation, potard 5 V : 192 k / 1,5 M | 0.9995  | 0.98 .. 1.02 | ok |
| gigue de periode a 192 k, potard 5 V | 119.6 ppm | 0 .. 3000 | ok |

## Wave Multipliers (carte 113)

| Mesure | Valeur | Limites | |
|---|---|---|---|
| section impaire, six cellules, fonction de transfert : erreur efficace | 1.356 mV | 0 .. 40 | ok |
| section impaire : erreur maximale | 3.958 mV | 0 .. 120 | ok |
| section haute (HI), limiteur a diodes : erreur maximale | 2.623 mV | 0 .. 60 | ok |
| section paire, commande 0 V : ecart des harmoniques 1..10 | 1.348 % | 0 .. 12 | ok |
| section paire, commande 5 V : ecart des harmoniques 1..10 | 4.442 % | 0 .. 12 | ok |
| section paire, commande 7 V : ecart des harmoniques 1..10 | 5.623 % | 0 .. 12 | ok |
| section paire, commande 9 V : ecart des harmoniques 1..10 | 8.086 % | 0 .. 12 | ok |
| section paire, commande 12 V : ecart des harmoniques 1..10 | 7.311 % | 0 .. 12 | ok |
| replieur, pire cas (sinus 4 V a 2095 Hz, FOLD 10) : repliement spectral, x2 | -40.55 dB | -200 .. -35 | ok |
| replieur, pire cas (sinus 4 V a 2095 Hz, FOLD 10) : repliement spectral, x4 | -52.05 dB | -200 .. -50 | ok |
| replieur, pire cas (sinus 4 V a 2095 Hz, FOLD 10) : repliement spectral, x8 | -79.98 dB | -200 .. -65 | ok |
| replieur, reglage courant (NTO a 524 Hz, FOLD 3) : repliement spectral, x2 | -108 dB | -200 .. -60 | ok |
| replieur, reglage courant (NTO a 524 Hz, FOLD 3) : repliement spectral, x4 | -137.2 dB | -200 .. -70 | ok |
| replieur, reglage courant (NTO a 524 Hz, FOLD 3) : repliement spectral, x8 | -137.1 dB | -200 .. -70 | ok |

## VCFQ (carte 112)

| Mesure | Valeur | Limites | |
|---|---|---|---|
| vcfq_a : frequence modele / SPICE | 0.9961  | 0.97 .. 1.03 | ok |
| vcfq_b : frequence modele / SPICE | 0.9937  | 0.97 .. 1.03 | ok |
| accord du ping, cadran 3 (120 Hz), 96 kHz | -0.2331 cents | -25 .. 25 | ok |
| amplitude du ping, cadran 3, 96 kHz | 4.899 V | 3.2 .. 6.5 | ok |
| accord du ping, cadran 3 (120 Hz), 192 kHz | -0.2331 cents | -25 .. 25 | ok |
| amplitude du ping, cadran 3, 192 kHz | 4.899 V | 3.2 .. 6.5 | ok |
| accord du ping, cadran 5 (481 Hz), 96 kHz | -0.2329 cents | -25 .. 25 | ok |
| amplitude du ping, cadran 5, 96 kHz | 4.926 V | 3.2 .. 6.5 | ok |
| accord du ping, cadran 5 (481 Hz), 192 kHz | -0.233 cents | -25 .. 25 | ok |
| amplitude du ping, cadran 5, 192 kHz | 4.926 V | 3.2 .. 6.5 | ok |
| accord du ping, cadran 7 (1924 Hz), 96 kHz | -0.2342 cents | -25 .. 25 | ok |
| amplitude du ping, cadran 7, 96 kHz | 8.121 V | 3.2 .. 10.5 | ok |
| accord du ping, cadran 7 (1924 Hz), 192 kHz | -0.2327 cents | -25 .. 25 | ok |
| amplitude du ping, cadran 7, 192 kHz | 8.212 V | 3.2 .. 10.5 | ok |
| accord du ping, cadran 9 (7696 Hz), 96 kHz | -1.087 cents | -25 .. 25 | ok |
| amplitude du ping, cadran 9, 96 kHz | 7.517 V | 3.2 .. 10.5 | ok |
| accord du ping, cadran 9 (7696 Hz), 192 kHz | -0.281 cents | -25 .. 25 | ok |
| amplitude du ping, cadran 9, 192 kHz | 7.289 V | 3.2 .. 10.5 | ok |
| BAND vers IN : auto-oscillation partie du bruit | 10.19 V | 5 .. 10.6 | ok |
| sans cable, Q a 8 : pas d'oscillation | 0.0001084 V | 0 .. 0.05 | ok |

## Resonant Equalizer (carte 202, filtres hauts corriges)

| Mesure | Valeur | Limites | |
|---|---|---|---|
| reponse flat (24 Hz - 14 kHz) : ecart efficace a SPICE | 0.1032 dB | 0 .. 0.8 | ok |
| reponse flat : ecart maximal | 0.4882 dB | 0 .. 2.5 | ok |
| reponse reso (24 Hz - 14 kHz) : ecart efficace a SPICE | 0.1858 dB | 0 .. 0.8 | ok |
| reponse reso : ecart maximal | 0.6635 dB | 0 .. 2.5 | ok |
| reponse comb (24 Hz - 14 kHz) : ecart efficace a SPICE | 0.2234 dB | 0 .. 0.8 | ok |
| reponse comb : ecart maximal | 0.6302 dB | 0 .. 2.5 | ok |
| reponse high (24 Hz - 14 kHz) : ecart efficace a SPICE | 0.2125 dB | 0 .. 0.8 | ok |
| reponse high : ecart maximal | 0.8914 dB | 0 .. 2.5 | ok |

## Cellule de gain, oscillateur, anneau, SSG

| Mesure | Valeur | Limites | |
|---|---|---|---|
| cellule log / antilog : ecart de loi exponentielle (SPICE) | 0.0975 dB | 0 .. 0.5 | ok |
| NTO, minimum a diodes (triangle) : erreur maximale | 31.06 mV | 0 .. 60 | ok |
| NTO : suivi 1 V/oct de 4 Hz a 4,2 kHz, 96 kHz, pire ecart | 8.674 cents | 0 .. 12 | ok |
| NTO : suivi 1 V/oct de 4 Hz a 4,2 kHz, 192 kHz, pire ecart | 8.675 cents | 0 .. 12 | ok |
| NTO : suivi 1 V/oct de 4 Hz a 4,2 kHz, 384 kHz, pire ecart | 8.675 cents | 0 .. 12 | ok |
| NTO, sinus : amplitude (mesure publiee : +-2 V) | 2.313 V | 1.9 .. 2.5 | ok |
| NTO, sinus : distorsion harmonique (valeurs du schema, pas de mesure publiee) | 5.606 % | 0.2 .. 8 | ok |
| NTO, dent de scie a 4,2 kHz : pire raie repliee, x2 | -52.54 dB | -200 .. -50 | ok |
| NTO, dent de scie a 4,2 kHz : pire raie repliee, x4 | -74.81 dB | -200 .. -60 | ok |
| anneau : bande laterale (X = Y = 2 V) | 0.684 V | 0.3 .. 1.2 | ok |
| anneau : rejet de X, limite par la compression de la paire (2 V) | -31.76 dB | -200 .. -28 | ok |
| anneau : rejet de Y | -100.8 dB | -200 .. -35 | ok |
| SSG en cycle : sommet du triangle | 4.321 V | 4.1 .. 4.6 | ok |
| SSG en cycle : creux du triangle | -0.4338 V | -0.7 .. -0.2 | ok |
| SSG, echantillonneur : tension saisie (2 V) | 2 V | 1.97 .. 2.03 | ok |
| SSG, maintien une seconde sans impulsion | 2 V | 1.9 .. 2.1 | ok |
| VCA : gain a 5 V | 0 dB | -0.2 .. 0.2 | ok |
| VCA : pente entre 2 et 4 V | 12 dB/V | 11.5 .. 12.5 | ok |
| VCA : fuite a 0 V | -96.14 dB | -200 .. -75 | ok |

## Boucles de retroaction, chaos, stabilite

| Mesure | Valeur | Limites | |
|---|---|---|---|
| FM croisee NTO A / B, boucle ouverte : planeite spectrale | 1.152e-10  | 0 .. 0.02 | ok |
| FM croisee NTO A / B, boucle fermee : planeite spectrale x | 3.094e+06  | 8 .. 1e+12 | ok |
| chaos deterministe : deux rendus de la meme unite, difference | 0  | 0 .. 0 | ok |
| NTO > replieur > VCFQ > FM, gain 0.02 : divergence apres 1 s d'un ecart de 1e-6 | 3.323e-07  | 0 .. 0.01 | ok |
| NTO > replieur > VCFQ > FM, gain 0.10 : divergence apres 1 s d'un ecart de 1e-6 | 1.099e-06  | 0 .. 3 | ok |
| NTO > replieur > VCFQ > FM, gain 0.50 : divergence apres 1 s d'un ecart de 1e-6 | 1.151  | 0.05 .. 3 | ok |
| NTO > replieur > VCFQ > FM, gain 1.00 : divergence apres 1 s d'un ecart de 1e-6 | 1.512  | 0.05 .. 3 | ok |
| 400 patchs aleatoires (jusqu'a 90 cables) : valeurs non finies ou hors rails | 0  | 0 .. 0 | ok |
| 400 patchs aleatoires : crete de sortie | 0.9924  | 0 .. 1 | ok |

## Unites : tolerances et derive

| Mesure | Valeur | Limites | |
|---|---|---|---|
| DSG en cycle : l'unite 1 se reproduit | 0 Hz | 0 .. 0 | ok |
| DSG en cycle : unite 1 / unite 2 | 0.9224  | 0.6 .. 1.7 | ok |
| DSG en cycle : les deux unites different | 7.759 % | 0.2 .. 70 | ok |

## Notes repetees

| Mesure | Valeur | Limites | |
|---|---|---|---|
| dsg1 de 2 s frappe toutes les 100 ms : frappe la plus faible contre la premiere | 0 dB | -1 .. 0.01 | ok |
| dtg1 de 2 s frappe toutes les 100 ms : frappe la plus faible contre la premiere | 0 dB | -1 .. 0.01 | ok |
| diviseur : rapport entre l'oscillateur et la pente | 7.071  | 1.9 .. 40 | ok |
| diviseur : ecart a un rapport entier | 0.07095  | 0 .. 0.12 | ok |

## Derive thermique et entree externe

| Mesure | Valeur | Limites | |
|---|---|---|---|
| DSG en cycle : excursion de hauteur en une minute | 22.22 cents | 0.3 .. 60 | ok |
| DSG en cycle : plus grand ecart d'une seconde a l'autre | 4.354 cents | 0 .. 15 | ok |
| NTO (four thermostate) : excursion de hauteur en une minute | 0.01056 cents | 0 .. 4 | ok |
| NTO : plus grand ecart d'une seconde a l'autre | 0.00958 cents | 0 .. 3 | ok |
| entree externe vers la sortie, 1 kHz : gain | -1.274 dB | -1.5 .. -0.8 | ok |
| entree externe : image a 47 kHz repliee | -168 dB | -300 .. -80 | ok |

## Cout de chaque circuit (ns par echantillon interne, entrees audio sur tous les jacks)

| Mesure | Valeur | Limites | |
|---|---|---|---|
| NTO A | 102.5 ns | 0 .. 200 | ok |
| SLOPE 1 | 63.28 ns | 0 .. 200 | ok |
| TRANSIENT 1 | 6.198 ns | 0 .. 200 | ok |
| SMOOTH / STEPPED | 38.16 ns | 0 .. 200 | ok |
| RANDOM SOURCE | 27.44 ns | 0 .. 200 | ok |
| VCM SQUEEZE | 21.14 ns | 0 .. 200 | ok |
| VCM ODD | 35.65 ns | 0 .. 200 | ok |
| VCM EVEN | 108 ns | 0 .. 200 | ok |
| VCFQ A | 42.98 ns | 0 .. 200 | ok |
| RESONANT EQ | 29.38 ns | 0 .. 200 | ok |
| RING | 30.83 ns | 0 .. 200 | ok |
| VCA 1 | 18.63 ns | 0 .. 200 | ok |
| UNIVERSAL AUDIO PROCESSOR | 39.36 ns | 0 .. 200 | ok |
| COMP 1 | 6.375 ns | 0 .. 200 | ok |
| SCHMITT | 4.389 ns | 0 .. 200 | ok |
| PROCESSOR 1 | 5.808 ns | 0 .. 200 | ok |
| PEAK / TROUGH | 1.629 ns | 0 .. 200 | ok |
| MIXER 1 | 1.283 ns | 0 .. 200 | ok |

## Processeur (un coeur de cette machine)

| Mesure | Valeur | Limites | |
|---|---|---|---|
| percussion (9 modules), Eco, 48 kHz (x2, 9 modules) | 2.753 % | 0 .. 25 | ok |
| percussion (9 modules), Studio, 48 kHz (x4, 9 modules) | 4.888 % | 0 .. 25 | ok |
| percussion (9 modules), High Fidelity, 48 kHz (x8, 9 modules) | 10.14 % | 0 .. 25 | ok |
| tout le rack en boucle, Eco, 48 kHz (x2, 29 modules) | 8.187 % | 0 .. 60 | ok |
| tout le rack en boucle, Studio, 48 kHz (x4, 29 modules) | 15.38 % | 0 .. 60 | ok |
| tout le rack en boucle, High Fidelity, 48 kHz (x8, 29 modules) | 30.92 % | 0 .. 60 | ok |
| percussion (9 modules), Eco, 96 kHz (x1, 9 modules) | 2.259 % | 0 .. 25 | ok |
| percussion (9 modules), Studio, 96 kHz (x2, 9 modules) | 5.479 % | 0 .. 25 | ok |
| percussion (9 modules), High Fidelity, 96 kHz (x4, 9 modules) | 11.12 % | 0 .. 25 | ok |
| tout le rack en boucle, Eco, 96 kHz (x1, 29 modules) | 7.982 % | 0 .. 60 | ok |
| tout le rack en boucle, Studio, 96 kHz (x2, 29 modules) | 16.38 % | 0 .. 60 | ok |
| tout le rack en boucle, High Fidelity, 96 kHz (x4, 29 modules) | 32.11 % | 0 .. 60 | ok |

140 mesures, 0 echec(s).
