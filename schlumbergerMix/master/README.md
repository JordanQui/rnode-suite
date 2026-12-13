# Schlumberger Master

Insérer l’effet sur le bus stéréo après les tranches. Live fournit la somme gauche/droite. Le trim excite les deux circuits du double fader TMP 5325. Le fader agit sur les pistes de potentiomètre en amont des amplis. La commande Mono replie la sortie en (G+D)/2. Les crête-mètres lisent le signal après le mute.

## Circuit retenu

Le feuillet 30 108 montre deux voies avec une piste de 5 kΩ chacune, chargée par 150 kΩ. Chacune reçoit le signal à travers 47 µF (C11/C12). Le curseur attaque un réseau 560 Ω / 470 pF puis un LF356. La contre-réaction associe 3,92 kΩ en parallèle avec 200 pF et un retour de 1,78 kΩ en série avec 47 µF. Le modèle partage le solveur de cette topologie avec le fader de tranche. Le trajet master entre directement sur les condensateurs du TMP 5325. Les deux commandes de niveau matérielles sont liées dans le plug-in. Les branches de préécoute sont supposées inactives. [Manuel Enertec TMP 5325, feuillets 24 789, 24 790 et 30 108](https://archives.doctsf.com/documents/afficher_document.php?num_doc=131551&num_fic=1)

La source de 50 Ω, la référence interne de −10 dBu pour −18 dBFS crête et les limites de sortie de ±13 V sont des hypothèses communes aux modèles du projet. Le schéma identifie le double fader et ses deux amplis de compensation. L’emplacement de ce module dans un châssis particulier, le circuit sommateur et le départ ligne restent à documenter.

## Mesure

La cible CMake `master_measure` utilise un sinus de 997 Hz, un fader à 0 dB et le canal droit silencieux. Le premier essai utilise une entrée à −18 dBFS crête avec le trim à 0 dB. Le second utilise une entrée à 0,8 pleine échelle et +24 dB de trim. Le programme extrait la fondamentale et le résidu sur une seconde entière après stabilisation. Il vérifie aussi l’isolation des deux canaux. Lancer `ctest --test-dir build-master -R master_tmp5325 -V` après compilation.
