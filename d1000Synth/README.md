# D1000Synth (RNODE D-1K)

Modélisation de circuit de la boîte à rythmes à lampes **Metasonix D-1000** (2010), en VST3 / AU / Standalone, interface RNODE. Les quatre voix de la machine sont jouées en **MIDI comme des pads**. Il n'y a pas de séquenceur : les notes viennent du DAW ou d'un contrôleur.

## Ce qu'on sait de la machine, ce qui est reconstruit

Ce qu'on connaît de la D-1000 vient de l'annonce Metasonix et des tests :

- quatre voix : deux tambours accordables et une caisse claire « plus dure », chacun un **filtre passe-bande à lampe qui sonne** (ringing filter), accordable par CV de moins de 20 Hz à plus de 2 kHz, résonance réglée par des trimmers internes ;
- une **cymbale** : bruit blanc **gaté par une pentode**, attaque réglable (bouton + CV) d'un clic sec à un « whoosh » ;
- une sortie mix à travers **un seul préampli à lampe**, que les niveaux du mix font saturer, plus une sortie séparée par voix ;
- une alimentation par adaptateur 12–16 V alternatif : tensions de plaque basses, lampes « affamées » (le son Metasonix).

Aucun schéma n'a été publié. Les circuits ci-dessous sont donc une **reconstruction** : la façon classique de réaliser ces fonctions avec des lampes (oscillateurs amortis en double-T de l'époque du Wurlitzer Sideman, porte à grille de suppression type 6AS6), résolue au niveau des composants.

## Ce qui est modélisé

| Circuit | Modèle |
|---|---|
| Voix DRUM 1 / DRUM 2 / SNARE | Une triode-pentode par voix (type ECF82). La **pentode** amplifie et inverse (étage à cathode autopolarisée, découplée). La **triode** en cathode follower attaque un **réseau double-T** placé dans la boucle de contre-réaction. À la fréquence du réseau, la contre-réaction disparaît et la boucle sonne comme un passe-bande. **7 nœuds (l'alimentation découplée, lente, est intégrée à part), analyse nodale modifiée, condensateurs en modèle compagnon trapézoïdal, Newton-Raphson sur tout le réseau non linéaire à chaque échantillon, en double.** |
| Lampes | Équations de Norman Koren (pentode petite à pente raide à 45 V, triode 12AU7 pour le follower, 12AX7 pour le préampli), dérivées exactes pour Newton. **Courant de grille** (diode puis résistance de charge d'espace) : il écrête les crêtes positives et charge les condensateurs de liaison, d'où un décalage de polarisation après une frappe forte. Coude de plaque (la pentode « touche le fond »), cut-off, courant d'écran. Dispersion d'émission d'une lampe à l'autre. |
| Accord (TUNE) | Les trois résistances du double-T sont des **cellules photorésistives** éclairées par le CV d'accord. Elles descendent vite (≈ 4 ms), remontent lentement (≈ 35 ms, plus lent encore dans le noir) et ne sont jamais tout à fait appariées. |
| DECAY | C'est le trimmer de résonance amené en façade : il déséquilibre la branche shunt du double-T, ce qui fait passer la boucle d'amortie à presque oscillante. Le bouton est **étalonné sur les pôles du circuit linéarisé** autour de son point de fonctionnement : analyse petit signal, recherche du pôle dominant par Newton complexe sur det(G + sC), table construite une fois par processus. DECAY donne donc le temps de décroissance à −60 dB (et TUNE la fréquence exacte du sonnement) ; à forte frappe, la lampe comprime par-dessus. Mesuré par le self-test : fréquence à ±3 % de 45 Hz à 900 Hz, T60 à ±10 % jusqu'à 300 Hz, plus long dans l'aigu (+50 % à 900 Hz avec 0,6 s demandé). |
| Déclenchement | Le trigger (0–5 V, velocity incluse) arrive par un condensateur de liaison (PUNCH) sur un **transistor NPN** avec résistance d'émetteur (Ebers-Moll résolu par Newton, saturation). Son collecteur tire la plaque de la pentode vers le bas. Une frappe douce reste sous le seuil Vbe (≈ 0,6 V) et s'éteint ; une frappe forte sature le transistor et fait claquer la plaque. |
| SNARE « HARD » | Même circuit, polarisation plus chaude (plaque à 16 V au lieu de 19 V : plus de gain, coude atteint plus tôt, harmoniques paires) et transistor de trigger plus fort. Mod **SNAP** : le bruit à travers sa propre pentode-porte. |
| CYMBAL | Bruit d'**avalanche** d'une jonction base-émetteur polarisée en inverse : blanc, avec un peu de bruit « popcorn » et de 1/f, bande limitée par l'ampli. Ce bruit attaque la grille 1 d'une **pentode 6AS6**, et la grille de suppression reçoit l'enveloppe. Le trigger charge un condensateur de maintien à travers une diode, qui se décharge par DECAY. Le condensateur de porte suit le condensateur de maintien à travers ATTACK : on obtient un clic quand ATTACK est court, un « whoosh » qui gonfle quand il est long. Le cut-off de la grille de suppression a une queue exponentielle, la plaque a son coude et sa capacité. TONE règle les condensateurs de liaison (passe-haut). |
| Préampli de mix | Une **12AX7 affamée à ≈ 45 V**, avec sa résistance de bus, son condensateur de liaison, la fuite de grille, le découplage de cathode et le Miller. Elle reste propre à 20 mV (gain 45, H2 −50 dB) et sature vers 0,6 V (le gain tombe à 19, H2 −8 dB). Quand la grille conduit, elle charge la liaison : le préampli « respire » après un coup fort. Les niveaux de voix et DRIVE déterminent la saturation. |
| Alimentation | Doubleur sur l'alternatif (ondulation à 100 / 120 Hz) et **réservoir partagé par toutes les lampes**. Les frappes tirent du courant et le rail baisse pour tout le monde. Chaque étage a son filtre RC de découplage. **HUM** simule un réservoir fatigué (plus d'ondulation) et la fuite filament-cathode (ronflement secteur). MAINS règle 50 / 60 Hz. |
| SWEEP | Mod : une enveloppe décroissante branchée sur le CV d'accord, jusqu'à 4 octaves au-dessus. Les cellules photorésistives la suivent avec leur traînée : la hauteur monte vite et redescend lentement. Pendant le balayage, le Q reste constant (comme avec un trimmer fixe). |

Le moteur tourne suréchantillonné (1x / 2x / 4x, 2x par défaut, décimateurs halfband d'evoPlugin). Une voix silencieuse n'est plus calculée, mais son état est conservé. Coût mesuré sur cette machine en 2x : 2 % d'un cœur au repos, ≈ 13 % sur un groove typique (kick, snare, charleston en croches, tom), ≈ 20 % quand toutes les voix sonnent longtemps en même temps. C'est nettement plus que pearlSynth (≈ 3,6 %), parce que chaque voix est un circuit complet résolu par Newton.

## Jeu

- **Pads** : chaque voix a sa note (par défaut GM : C1 36 = DRUM 1, D1 38 = SNARE, F#1 42 = CYMBAL, A1 45 = DRUM 2). **LEARN** sur un pad assigne la prochaine note MIDI reçue. Un clic sur le pad le frappe, et plus on clique haut, plus la frappe est forte. Le mapping des notes suit le projet, pas le kit.
- **Velocity** : elle règle la tension du trigger. VEL SENS 0 % donne toujours 5 V, comme l'entrée de la machine.
- **Sorties** : Mix (le préampli, mono sur les deux canaux) plus 4 sorties séparées optionnelles (Drum 1, Drum 2, Snare, Cymbal), à activer dans le DAW. Ce sont les sorties directes des voix, avant le préampli et après leur niveau.
- **DISTORTION** : l'étage de distortion de l'Evolver avec son gate, comme sur nos autres synthés. Il est placé après le préampli, avant OUTPUT.

## Kits d'usine

Init, D-1000 Stock (sans sweep, comme la boîte sortie du carton), Heavy Tube Kick, Starved Electro, Blown Preamp, Tube Bongos, Zaps, Whoosh, Metal Pings, Sub Drop, Hum Box. Le dossier `demos/` contient un groove de 2 mesures rendu avec chacun (`d1k_render`).

Kits utilisateur : `~/Library/Audio/Presets/RNODE/D1000Synth/*.d1kpreset`.

## Build

Les librairies sont celles d'evoPlugin (JUCE) : un dossier `libs/` local est utilisé s'il existe, sinon `../evoPlugin/libs` (ou `-DD1K_LIBS_DIR=...`).

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j8
./build/d1k_selftest_artefacts/Release/d1k_selftest          # kits, pads, learn, presets, état, circuits
HITS="0.05:0,0.3:2,0.55:1,0.8:3" ./build/d1k_render 1 kit.wav 2  # rendu WAV d'un kit (+ % CPU)
DIRECT=2 HITS="0.05:2" ./build/d1k_render 0 snare.wav 1          # sortie directe d'une voix
./build/d1k_snapshot_artefacts/Release/d1k_snapshot ui.png       # capture de l'interface
```

Le self-test vérifie aussi les modèles : points de fonctionnement des lampes au repos, fréquence et T60 mesurés contre TUNE / DECAY, seuil du transistor de trigger, et distorsion du préampli (propre à faible niveau, compression et harmoniques paires une fois poussé).

Références : annonce Metasonix D-1000 (NAMM 2010), N. Koren, « Improved VT models for SPICE simulations ».
