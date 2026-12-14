# Airnode · Schlumberger UPS 5000

Bibliothèque C++17 et insert mono/stéréo AU et VST3. La configuration étudiée associe la carte **TME 5310, plan Enertec 30 104**, au **TMP 5321, carte de fader 513 962**. Le modèle utilise les valeurs du schéma pour calculer la réponse de la tranche à chaque position des commutateurs. Le gain d’entrée et le fader sont à 0 dB au démarrage, la correction est engagée au neutre et le bruit est désactivé.

Le moteur a été comparé aux équations du circuit et à ngspice. La réponse d’une tranche physique, les propriétés magnétiques du transformateur et la distorsion à faible niveau restent à mesurer. Le [dossier technique](docs/circuit.md) détaille les sources et les frontières du modèle.

## Utilisation

Dans un hôte compatible, charger **RNODE / schlumbergerMasterFX** en insert sur la sortie mono ou stéréo de l’instrument. Les trois bandes offrent neuf crans de −12 à +12 dB. « EQ hors » commute le correcteur S8 et conserve l’entrée, les filtres IC2 et le fader. « Bypass » restitue le signal sec avec compensation de latence. Double-cliquer sur le gain ou le fader rappelle 0 dB.

## Intégration dans le mixeur

Ajouter ce dossier par `add_subdirectory` et lier la cible `schlumberger_strip`. Le moteur ne dépend que de la bibliothèque standard. Une instance appartient à une tranche. L’identifiant stable de tranche détermine les tirages de composants et les séquences de bruit. La stéréo utilise deux circuits indépendants dont les commandes sont liées.

```cpp
#include "dsp/ChannelStrip.h"

struct MixerChannel {
    airnode::ChannelStrip strip;

    bool prepare(double rate, std::uint32_t persistentTrackId) {
        return strip.prepare(rate, persistentTrackId);
    }

    void render(float* left, float* right, std::size_t frames,
                const airnode::StripParameters& snapshot) {
        strip.setParameters(snapshot);
        strip.process(left, right, frames);
    }
};
```

Appeler `prepare` hors lecture à chaque changement de fréquence et publier `latencySamples()` à l’hôte. En mono, passer `nullptr` pour la droite. En stéréo, fournir deux tampons distincts. Le thread audio reçoit une copie cohérente des paramètres. Les appels à la même instance sont sérialisés par son propriétaire. Les rappels de projet AU/VST3 restaurent paramètres et identifiant.

## Compilation et vérification

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DSCHLUMBERGER_PLUGIN=ON
cmake --build build --target SchlumbergerInsert_AU strip_hosttest strip_lab -j 6
ctest --test-dir build --output-on-failure
build/strip_lab bench
```

Sur les systèmes sans Audio Unit, compiler les cibles `strip_hosttest` et `strip_lab`. La cible de test hôte construit son VST3. La bibliothèque seule se construit avec `SCHLUMBERGER_PLUGIN=OFF`. JUCE est recherché dans `../evoPlugin/libs/JUCE` ou à l’emplacement fourni par `SCHLUMBERGER_JUCE`. Les mesures spectrales utilisent Python et NumPy. Le contrôle indépendant du schéma utilise ngspice. Ces dépendances servent uniquement aux tests.

Les valeurs brutes sont dans [les mesures audio](docs/measurements.csv), [le benchmark](docs/cpu.csv) et [la comparaison ngspice](docs/spice-check.txt).
