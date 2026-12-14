# ClapSynth (RNODE CLP-1)

Un seul son : le clap de 909 de référence (`clapmeter.aiff`), refait en **synthèse additive**, et les quelques réglages qui ont un sens dessus. VST3 / AU / Standalone.

Tous les réglages à leur valeur par défaut redonnent l'enregistrement : différence de −112 dB à 44,1 kHz.

## Réglages

| | Plage | Par défaut | Effet |
|---|---|---|---|
| **Tone** | ±12 demi-tons | 0 | déplace la résonance (1 kHz), sans changer la durée ni le volume |
| **Air** | ±18 dB | 0 | niveau des sinus au-dessus de la résonance, à volume constant |
| **Hands** | 1 à 8 | 4 | nombre de frappes, la dernière comprise |
| **Spacing** | 25 à 400 % | 100 % | temps entre les frappes (100 % = 11 ms en moyenne) |
| **Decay** | 25 à 400 % | 100 % | longueur de la dernière frappe |
| **Variation** | 0 à 100 % | 0 | 0 = toutes les frappes identiques ; au-delà, chaque frappe retire son bruit et bouge un peu ses mains |
| **Level** | −40 à +6 dB | 0 | 0 dB = niveau de l'enregistrement, qui crête à 0 dBFS |

N'importe quelle touche joue le même clap, la vélocité règle le niveau. Une nouvelle frappe coupe la précédente, comme sur la 909. Les note-off sont ignorés.

## Modèle

`tools/analyse.py` coupe l'enregistrement à ses quatre frappes (0 / 10,2 / 21,7 / 32,3 ms). Chaque frappe = une enveloppe de niveau × une somme de 257 sinus espacés de 86 Hz, dont les amplitudes et les phases sont renouvelées toutes les 5,8 ms, en fondu. Une **couleur** lissée (spectre selon le temps) est mesurée à côté. Le résultat est `src/dsp/ClapData.h`.

Les réglages agissent sur les sinus, jamais sur de l'audio (`src/dsp/Additive.h`) :

- Tone et Decay déplacent la couleur : chaque sinus garde sa fréquence et sa phase, seule son amplitude suit. C'est ce que fait le filtre de la 909 à son bruit.
- Une frappe s'arrête où la suivante commence : un seul VCA.
- Au-delà des 4 mains ou de la queue mesurées, les sinus gardent la couleur et prennent d'autres phases.

Pas de suréchantillonnage ni de latence : une somme de sinus ne replie pas. Moins de 1 % d'un cœur à 48 kHz, doubles croches comprises (`clp_render`).

Il n'y a pas d'étage chaleur analogique : il éloignerait le son de la référence.

`ClapData.h` permet de reconstituer l'enregistrement : à traiter comme du matériau audio avant toute publication du dépôt.

## Compiler, vérifier

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j8                     # installe le plugin
build/clp_selftest_artefacts/Release/clp_selftest clapmeter.aiff
```

- `clp_render out.f32 [param=valeur ...]` : rendu hors ligne ; `tools/compare.py clapmeter.aiff out.f32` le compare à la référence.
- `tools/analyse.py clapmeter.aiff src/dsp/ClapData.h` : refait l'analyse. Les onsets sont écrits dans le script : à relire pour un autre enregistrement.
- `clp_snapshot` : image de l'interface.

Presets : `~/Library/Audio/Presets/RNODE/ClapSynth`.

La version précédente (14 moteurs de la MDM1) est dans l'historique git. Un projet fait avec elle s'ouvre sur le clap de référence.
