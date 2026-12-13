# 3. Architecture

```
src/dsp/Common.h        maths rapides, tables antidérivées, BLEP, bruit, tolérances
src/dsp/Modules.h       un struct par circuit : setup / update / step
src/dsp/Rack.h          registre (modules, jacks, potards), câbles, compilation du patch
src/dsp/Oversampling.h  décimateur demi-bande de la suite
src/dsp/Engine.h        moteur temps réel
src/PluginProcessor.*   hôte, MIDI, état ; src/PresetManager.* presets ; src/ui/RackView.* panneau
tools/validate.cpp      tests et mesures ; render.cpp rendu hors ligne ; make_presets.py banque
spice/run_refs.py       références ngspice (résultats dans spice/ref)
```

`Rack.h` est la seule liste de modules, de jacks et de potards : le moteur, les paramètres de l'hôte, les
presets et le panneau en découlent. 30 modules, 95 entrées, 73 sorties, 84 potards, 96 câbles au plus.

## Du patch au calcul

1. Depuis OUTPUT, on remonte les câbles : un module qui n'atteint pas la sortie n'est pas calculé.
2. L'algorithme de Tarjan groupe les modules en composantes fortement connexes, dans l'ordre du signal.
3. Hors boucle, un module traite son bloc d'un coup, **sans aucun retard**.
4. Les modules d'une boucle avancent ensemble échantillon par échantillon. Seuls les câbles qui referment la
   boucle ont **un échantillon interne** de retard : 5,2 µs en Studio à 48 kHz, 2,6 µs en High Fidelity.
5. Chaque module connaît ses entrées branchées et ses sorties utilisées : ce qui ne sert pas est sauté.

Il n'y a pas de distinction entre audio, modulation et enveloppe : tout câble est au taux interne, continu compris.

La compilation se fait hors du thread audio. Le plan, de taille fixe, passe par un triple tampon sans verrou ;
un câble conservé garde son gain, un câble neuf est branché d'un coup (son front démarre un cycle), un module
qui rentre dans le patch part du repos. Aucune allocation dans `processBlock` (vérifié par `serge_smoke`).

## Qualité

| | 44,1 / 48 kHz | 96 kHz | Usage |
|---|---|---|---|
| Eco | ×2 | ×1 | beaucoup d'instances |
| Studio | ×4 | ×2 | par défaut |
| High Fidelity | ×8 | ×4 | rendu, replieurs et boucles extrêmes |

Suréchantillonnage localisé en plus dans ODD (×2). Les oscillateurs et comparateurs corrigent leurs fronts
dans l'échantillon (polyBLEP / BLAMP). La latence du décimateur est déclarée à l'hôte. À qualité différente,
un patch stable sonne pareil ; un patch chaotique suit une autre trajectoire.

Les potards sont lissés (6 ms) par pas de 16 échantillons de l'hôte au plus. VOLUME agit *avant* l'ampli de
sortie : un excès sature un ampli op au taux interne, jamais le convertisseur.

## État et presets

Les potards sont des paramètres de l'hôte. Les câbles sont un état, enregistré par nom de jack
(`ntoA.SINE|vcfA.IN|0.5`) dans la session et dans les fichiers `.sergepreset`. QUALITY et UNIT appartiennent
à l'instance. Presets utilisateur : `~/Library/Audio/Presets/RNODE/Serge`.

## MIDI

Jacks de KEYBOARD / MIDI : PITCH (1 V/oct, 0 V = note 48), GATE, TRIG (1,5 ms), VEL, TOUCH (canal ou
polyphonique), WHEEL (CC 1), BREATH (CC 2), FOOT (CC 4), BEND (±5 V). L'instrument est monophonique,
priorité à la dernière note.

## SIMD

L'égaliseur est en tableaux que le compilateur vectorise en NEON. Les autres circuits ont une récurrence par
échantillon : le gain vient des formes fermées, des tables et des modules sautés, pas de SIMD écrit à la main.
