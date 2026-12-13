# RNODE E340 Cloud Synthesizer

Instrument pour macOS en Audio Unit, VST3 et application autonome. Chaque note joue un nuage de deux, quatre ou huit oscillateurs. La banque embarquée propose 128 sons, dont 44 percussions, 20 textures et 16 patches consacrés au module.

## Prise en main

- **Slow Beating** permet d'entendre le battement de deux oscillateurs. Maintenir une note grave puis augmenter Spread. Avec Chaos à zéro, le battement reste périodique.
- **Buried Bell** associe un impact court à une plaque résonante. Strike Decay règle l'excitation, Body Decay la durée de la résonance.
- **Lorenz Weather** explore une texture évolutive. La matrice indique les destinations de la pression, de la molette et du souffle pour chaque preset.

Dans la section E340, **Outputs / MIX** envoie le nuage à la chaîne complète. **L / R** donne accès aux deux formes simultanées sur un bus stéréo. Monter Saw Out et Sine Out puis écouter respectivement les canaux gauche et droit. Les deux sorties suivent les mêmes phases et la même synchronisation. L'enveloppe de note, l'expression, le volume et la protection de sortie restent actifs. En mono, le processeur somme les deux canaux à demi-niveau.

Les pages du manuel technique décrivent les hypothèses du modèle, la chaleur RNODE et les mesures. [Modèle](docs/01-modele.md) · [Validation](docs/02-validation.md)

## Compilation et essais

Depuis le dossier e340Synth, avec Apple Clang, CMake et les dépendances JUCE et madronalib de la suite dans le dossier voisin evoPlugin/libs :

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DE340_INSTALL_PLUGINS=OFF
cmake --build build -j 8
ctest --test-dir build --output-on-failure
build/e340_validate cpu
mkdir -p build/ecoutes
build/e340_render wav build/ecoutes 'Buried Bell'
```

Les trois produits se trouvent dans `build/E340_artefacts/Release`. L'option `E340_INSTALL_PLUGINS=ON` active la copie locale des plug-ins lors de leur édition de liens. L'application autonome permet de choisir les périphériques audio et MIDI. Les sons utilisateur sont enregistrés dans `~/Library/Audio/Presets/RNODE/E340`.
