# RNODE Suite

Une famille de plug-ins audio **VST3 / AU / Standalone** (JUCE, C++17) : synthés à modélisation analogique,
machines de percussion, samplers granulaires et un effet de bus master. Dans les DAW, tous apparaissent
sous le fabricant **RNODE**.

| Dossier       | Plug-in        | En bref |
|---------------|----------------|---------|
| `evoPlugin`   | EvoPlugin      | Synthé hybride analogique/numérique de l'esprit Evolver, 4 oscillateurs (dont moteurs Plaits), LFO morphants façon Nozoid OCS-2 |
| `metaSynth`   | MetaSynth      | Synthé inspiré de l'architecture *Metaphysical Function* (Reaktor) |
| `ppgSynth`    | PpgSynth       | Modélisation PPG Wave 2.2 / 2.3 (tables d'ondes 8 bits, filtre SSM 2044) |
| `granuSynth`  | GranuSynth     | Synthé granulaire inspiré des GR-1 / GR-2 |
| `kryptSynth`  | KryptSynth     | Sampler granulaire à pads inspiré de Krypt (Reaktor) |
| `evry1`       | EVRY-1         | Pool de synthés MPE du studio SuperCollider, en un seul plug-in |
| `kickSynth`   | KickSynth      | Piste Kick de la boîte à rythmes MDM1 |
| `snareSynth`  | SnareSynth     | Piste Snare de la MDM1 |
| `tomSynth`    | TomSynth       | Piste Tom de la MDM1 |
| `hihatSynth`  | HihatSynth     | Piste Hi-hat de la MDM1 |
| `clapSynth`   | ClapSynth      | Clap de 909 en synthèse additive |
| `melowtroncSynth` | Melowtronc  | Mellotron 400 : 35 bandes à trois pistes, cabestan, préampli et ampli de ligne modélisés |
| `pearlSynth`  | PearlSynth     | Modélisation d'une voie de la Pearl Syncussion SY-1 |
| `masterFX`    | MasterFX       | Tranche de bus façon console SSL 4000 G pour le master |
| `cloudFX`     | CloudFX        | Effet granulaire : le Clouds de Mutable Instruments (code d'origine, 32 kHz) dans l'interface RNODE |
| `d1000Synth`  | D1000Synth     | En chantier |

## Compiler

Les bibliothèques partagées (JUCE, Mutable Instruments eurorack, madronalib) sont des submodules dans
`evoPlugin/libs`, utilisés par tous les plug-ins :

```sh
git clone --recursive https://github.com/JordanQui/rnode-suite.git
cd rnode-suite/evoPlugin
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j8
```

Même chose dans chaque dossier de plug-in. Les plug-ins sont copiés dans
`~/Library/Audio/Plug-Ins` après la compilation (macOS).

## Non inclus

Les enregistrements audio de référence (`evoPlugin/assets`) et les banques de samples
(`granuSynth/samples`, `kryptSynth/samples`) ne sont pas publiés. GranuSynth et KryptSynth fonctionnent
avec n'importe quel dossier de samples choisi dans l'interface.

## Licence

Code RNODE : **GNU AGPL v3** (voir `LICENSE`), ce qui est compatible avec la licence open source de JUCE.

Code tiers, chacun sous sa propre licence :
- [JUCE](https://github.com/juce-framework/JUCE) — AGPLv3 / commerciale
- [Mutable Instruments eurorack](https://github.com/pichenettes/eurorack) (Émilie Gillet) — MIT, GPLv3 pour certains fichiers ; des extraits sont aussi copiés dans `evry1/libs` et `tomSynth/libs`, et deux fichiers de Clouds corrigés dans `cloudFX/src/mi_patches`
- [madronalib](https://github.com/madronalabs/madronalib) — MIT
- [libsamplerate](https://github.com/libsndfile/libsamplerate) (`evry1/libs`) — BSD-2
- [VSCO 2 Community Edition](https://github.com/sgossner/VSCO-2-CE) et [VCSL](https://github.com/sgossner/VCSL) (Versilian Studios, Sam Gossner) — CC0 ; les bandes de `melowtroncSynth/tapes` en sont tirées

Les noms d'instruments cités (Evolver, PPG Wave, Syncussion, Krypt, Reaktor, SSL, Nozoid, Clouds, Mellotron…) appartiennent
à leurs propriétaires. Ils servent seulement à décrire l'inspiration ; ce projet n'est affilié à aucun d'eux.
