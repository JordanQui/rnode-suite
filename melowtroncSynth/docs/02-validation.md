# Validation

## Amplificateurs contre ngspice (`mlt_validate spice/ref`)

Les références viennent des schémas simulés en entier (`spice/m400.inc`, `spice/run_refs.py`). Le modèle tourne à 96 kHz.

| Mesure | Écart maximal |
|---|---|
| Préampli, 40 Hz – 15 kHz | 0,4 dB (formule), 0,65 dB de plus au calcul à 96 kHz |
| Volume, tonalité et ampli de ligne, 5 positions | 0,4 dB |
| Préampli, fondamentale à 1 kHz jusqu'à 25 mV | 0,1 dB |
| Ampli de ligne, fondamentale à 1 kHz jusqu'à 7 V | 0,2 dB |

Préampli en écrêtage à 16 mV : harmonique 2 à 17,5 % (SPICE : 20,6 %), harmonique 3 à 8,4 % (9,6 %).

Écarts connus :
- **Sous l'écrêtage**, le modèle est parfaitement linéaire. Le circuit a 0,1 à 0,4 % d'harmonique 2.
- **Ampli de ligne écrasé** (5 V et plus à l'entrée) : harmonique 2 à 5 %, contre 14 à 16 % dans SPICE. Le point de repos du circuit s'y déplace, pas celui du modèle.
- **Blocage après 0,3 s de surcharge** : même durée (90 ms bloqué, repos retrouvé en une demi-seconde environ), mais le rebond est plus ample : −10,9 V contre −7,5 V, puis +7,1 V contre +3,9 V.

## Plug-in (`mlt_selftest`)

Banque d'usine, changement de programme, justesse (Transpose, Pitch, demi-vitesse, pitch bend, 24-EDO), fin de bande à 8 s, boucle de 20 s, ressort, étendue du clavier, sustain, moteurs sous 4 et 10 touches, position des têtes, contrôleurs, MPE (bend, pression et slide par note, note relâchée, même touche sous deux doigts, changement de mode), changement de bande sous une note tenue, dossiers utilisateur, état et fichiers de presets, 75 réglages extrêmes tirés au hasard à 44,1, 96 et 192 kHz. Tout passe.

`auval -v aumu Mlw1 Rnod` passe. Les VST3 et AU installés ont été chargés dans un petit hôte JUCE : ils trouvent leurs bandes, jouent, et ouvrent leur fenêtre. Le bend (canal 1 et MPE) et l'aftertouch vers VCA (MPE et polyphonique) ont été mesurés à travers eux.

## CPU

48 kHz, blocs de 128, suréchantillonnage 2x, temps du thread audio en part du temps réel :

| | 0 touche | 1 | 4 | 10 |
|---|---|---|---|---|
| Init (mono) | 0,1 % | 0,9 % | 1,3 % | 2,3 % |
| Wide Section (stéréo, deux pistes) | 0,1 % | 1,5 % | 2,0 % | 3,0 % |

## Bandes (`tools/check_tapes.py`)

Écart médian de justesse de 1,5 à 3,1 cents. Les valeurs de 500 cents que l'outil annonce sur une touche de l'orgue et une du vibraphone sont des erreurs de détection : au spectre, toutes les touches de ces deux bandes sont à 7 cents près. Deux notes gardent un creux de niveau : sax 64 (−13 dB) et cor 77 (−12 dB).

## Pas vérifié

Personne n'a écouté le résultat : bandes, presets et équilibres ont été jugés par des mesures. Rien n'a été comparé à un vrai Mellotron.
