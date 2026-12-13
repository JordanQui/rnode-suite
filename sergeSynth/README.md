# Serge

Synthétiseur modulaire virtuel de la suite RNODE : des modèles des circuits Serge, entièrement patchables, pour
la percussion sombre et expérimentale. VST3, AU et application autonome (macOS, Apple Silicon).

Deux NTO, deux Slope (DSG), deux Transient (DTG), Smooth / Stepped, Random Source, les trois Wave Multipliers,
deux VCFQ, Resonant EQ, Ring, deux VCA, Universal Audio Processor, comparateurs, Schmitt, processeurs,
Peak / Trough et mélangeurs. Toute sortie va dans toute entrée, en audio comme en continu, boucles comprises.

Ce plug-in n'est ni affilié aux ayants droit du Serge Modular, ni approuvé par eux. Les modèles suivent les révisions listées dans
`docs/01-recherche.md` et n'ont pas été comparés à un appareil réel.

## Jouer

- Glisser d'un jack à l'autre : câble. La perle du câble est un atténuverteur (glisser ; double clic : inverser ; clic droit : débrancher).
- Page PATCH LIST : les mêmes câbles en liste, au dixième de pour cent.
- CORDS : câbles pleins, estompés ou cachés. Survoler un jack montre les siens.
- 120 presets. 001-072 : percussions sombres, selon la méthode de la banque Evolver (un excitateur frappe des résonateurs) : bois, surfaces, peaux, pings, caisses, grains, friction, et claviers où chaque touche est un autre objet. 073-120 : frappés, métal, repliés, pentes, friction, chaos.
- Vélocité = frappe, molette = matière, aftertouch = le corps respire. Sur 001-072, le souffle (CC 2) ouvre une rugosité à vitesse audio, comme le slide de la banque Evolver.

## Construire

```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build -j8
python3 spice/run_refs.py                                     # références ngspice (déjà dans spice/ref)
build/serge_validate spice/ref docs/04-validation.md         # tests et mesures de chaque circuit
python3 tools/make_presets.py --render build/serge_render    # régénère et calibre la banque
build/serge_smoke_artefacts/Release/serge_smoke             # plug-in sans hôte
```

JUCE vient de `../evoPlugin/libs/JUCE` (ou `libs/JUCE`).

## Processeur

Part d'un cœur d'Apple M2, mesurée par `serge_validate` :

| | Percussion 48 kHz | 96 kHz | 29 modules en boucle 48 kHz | 96 kHz |
|---|---|---|---|---|
| Eco | 2,7 % | 2,3 % | 8,1 % | 7,8 % |
| Studio | 4,9 % | 5,3 % | 15,3 % | 16,1 % |
| High Fidelity | 10,0 % | 11,0 % | 30,6 % | 31,7 % |

Les presets 001-072 emploient plus de modules : médiane 4,8 % en Eco, 9,2 % en Studio, 18,6 % en High Fidelity (48 kHz).

## Documentation

1. [Recherche et révisions](docs/01-recherche.md)
2. [Modèles, niveau de preuve et hypothèses](docs/02-modeles.md)
3. [Architecture](docs/03-architecture.md)
4. [Résultats de validation](docs/04-validation.md)
