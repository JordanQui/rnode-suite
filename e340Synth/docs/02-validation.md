# Validation du E340

Mesures du 7 décembre 2026 sur macOS arm64, compilation Release. Le banc DSP rend le signal du moteur. Le test processeur utilise les paramètres et le MIDI de JUCE. Le test d'hébergement charge le bundle VST3 en tant qu'instrument. Les journaux détaillés de cette compilation se trouvent dans le dossier build.

## Son et stabilité

| Essai | Résultat |
| --- | --- |
| Distribution des huit sinus | Écart maximal de 0,37 Hz entre les pics FFT et la loi implémentée à 1 kHz, pour des bins de 0,73 Hz. À 440 Hz, Spread sur 1 donne 0,44 Hz de désaccord maximal. |
| Battements et densité | Pour un écart de 5,97 Hz, 25 minima sur quatre secondes. Aux densités 2, 4 et 8, les niveaux RMS de la séquence sont respectivement −7,8, −10,8 et −13,8 dB. |
| Chaos | Écart maximal de 1 % sur la dispersion testée. Corrélation entre oscillateurs inférieure à 0,028. Six bandes distinctes au réglage par paliers. |
| Reconstruction | Réponse du modèle à −2,79 dB à 10 kHz. THD de 0,00004 % sur le sinus direct à 440 Hz selon la mesure des harmoniques 2 à 19. Le test confirme simultanément la seconde harmonique de la rampe sur le canal gauche. |
| Aliasing | À 2×, énergie repliée de la rampe à −89, −84 et −79 dB relativement aux harmoniques pour 440, 1 760 et 3 520 Hz. Avec hard sync, −71 dB sur le cas testé. |
| Attaque | Première sortie après 0,54 ms et seuil de 70 % après 0,65 ms en mode Align, attaque de 0,2 ms. La latence de décimation de ce cas est incluse. |
| Chaleur | À 220 Hz, H2 passe de −49 à −26 dB et H3 de −72 à −22 dB lorsque l'amplitude d'essai passe de 0,1 à 2. Après une salve, la polarisation de l'ampli varie de 310 mV dans le modèle. |
| Feedback et relâchement | Une minute simulée à feedback maximal donne une crête de 0,98. Les 1 500 patches de stress restent finis et les notes finissent par s'éteindre. |

Les FFT et les seuils vérifient le modèle par rapport à ses lois et aux spécifications accessibles. La campagne ne comporte pas de prise matérielle étalonnée aux mêmes réglages. Les coefficients de Spread, les six fréquences de bruit et la reconstruction restent donc des approximations. [Spécifications du module](https://synthtech.com/eurorack/E340/)

## Intégration

- Les 128 sons d'usine ont été rappelés et rendus en double précision. Le compteur de l'essai détecte zéro appel à l'opérateur C++ new instrumenté pendant ces callbacks. Le clavier d'écran, la sélection MIDI et la restauration dans une seconde instance sont testés.
- Le VST3 installé a été scanné, chargé et joué à 44,1, 48 et 96 kHz. Les essais incluent des blocs impairs et des blocs d'un échantillon à 44,1 et 48 kHz, le relâchement, le rappel d'état et le redimensionnement de l'éditeur. L'automation de Spread, Chaos, Chaos BW et Fold pendant le jeu conserve une sortie audible et finie.
- L'AU installé a passé la validation Apple avec `auval -v aumu E340 Rnod`. Les binaires AU, VST3 et autonome sont arm64.

## Coût multi-instance

Chaque instance joue quatre notes tenues à 48 kHz, avec huit oscillateurs par note, Ring, Lock, modulation de phase et feedback. Le banc enchaîne les moteurs sur un seul thread, en blocs de 128 échantillons, en qualité 2×. La moyenne est le temps CPU du thread divisé par la durée audio. Le maximum est calculé par bloc après démarrage. L'affichage, les pilotes audio et l'ordonnancement de la station de travail sont hors mesure.

| Instances | Moyenne d'un cœur | Pire bloc, rapporté à sa durée audio |
| ---: | ---: | ---: |
| 4 | 13,1 % | 20,3 % |
| 8 | 26,3 % | 32,0 % |
| 16 | 52,5 % | 68,6 % |

Ces chiffres correspondent à la passe après compilation. Pendant une compilation concurrente, 16 instances ont atteint 82,9 % en moyenne et 154,5 % sur le pire bloc. Sur une seule instance à huit voix avec tous les traitements du patch de stress, la meilleure des cinq passes mesurait 10,02 % d'un cœur en 2× et 5,44 % en 1×.
