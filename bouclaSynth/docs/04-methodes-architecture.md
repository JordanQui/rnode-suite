# 4. Méthodes numériques, modes qualité, matrice de modulation

## Principes

- Double précision partout. Aucune allocation ni verrou dans `step()` / `render()` : les tampons sont alloués dans `setup()`.
- Chaque circuit est résolu au niveau composant : analyse nodale modifiée, condensateurs en compagnons trapézoïdaux (Euler implicite pour un pas après un changement de topologie, et pour les états d'amplis op raides), Newton-Raphson avec jacobien analytique et limitation de pas (jonctions, entrées d'amplis op).
- Les références SPICE (ngspice 47, `spice/run_refs.py`) utilisent **les mêmes lois de composants** que le C++. Elles valident l'algèbre du réseau et les solveurs, pas les lois elles-mêmes. Celles-ci sont validées contre les fiches techniques (vactrol, zener) ou restent des hypothèses déclarées.
- Pas de bruit, de saturation ou de dérive ajoutés « pour faire analogique ». Ce qui varie d'une voix à l'autre, ce sont les tolérances des composants, tirées dans les classes indiquées sur les dessins.

## Suréchantillonnage et modes qualité

Décimation : cascade de demi-bandes FIR à phase linéaire (Kaiser), en double. Le dernier étage, celui qui porte la vraie contrainte, est long (63 ou 95 coefficients), les précédents sont courts. Le retard de groupe est publié (`Voice::latency()`) pour la compensation de latence de l'hôte.

| Mode | Suréch. | Cellules du 259 | Décimateur | Usage |
|---|---|---|---|---|
| Eco | x2 à 48 kHz, x1 à 96 kHz | statiques + ADAA | court | jeu polyphonique, CPU réduit |
| Studio | x4 à 48 kHz, x2 à 96 kHz | statiques + ADAA | court | temps réel |
| Ultra | x8 à 48 kHz, x4 à 96 kHz | statiques + ADAA | long (> 120 dB) | temps réel, CPU élevé |
| Reference | x32 | dynamiques (CA3160) | long | rendu hors ligne |

Différences mesurées (`docs/05-resultats-validation.md`) :

- fidélité au circuit : Reference 1–2,6 % d'écart à SPICE, Studio / Ultra jusqu'à 8 % à 1 kHz / 5 V (CA3160 supposés idéaux) ;
- aliasing du repliement (sinus 5 V) : Studio 53–106 dB, Ultra 73–125 dB selon f0. Reference n'a pas d'ADAA et reste à 49–109 dB : **point ouvert**, voir plus bas ;
- 292C : 0,17 dB d'écart de réponse à x4, 0,7 dB à x2 (compression du trapèze à 20 kHz). Eco accepte ce compromis ; Studio conserve x4.

## Matrice de modulation (`src/dsp/ModMatrix.h`)

Elle remplace les câbles et atténuateurs du système 200. Tout se somme **en volts** sur les entrées CV des modules, et c'est l'étage d'entrée de chaque module qui convertit (convertisseur expo à 1,2 V/oct, étage V-I des LED de vactrol…).

Organisation reprise de l'Evolver RNODE :

- **Routages MIDI fixes**, chacun avec sa quantité et sa destination : vélocité, mod wheel (CC1), pression, **breath (CC2)**, **foot (CC4)**, expression (CC11), slide (CC74). CC1, 2, 4 et 11 acceptent leur LSB (CC33, 34, 36, 43) pour 14 bits.
- **8 slots génériques** : source, quantité (−100…100 %), destination. Les quantités des slots sont elles-mêmes des destinations. Un slot qui module un slot suivant agit tout de suite, un slot précédent un bloc plus tard (ordre de l'Evolver).
- Sources MIDI aussi disponibles dans les slots : vélocité, note, gate, pression polyphonique, pitch bend, mod wheel, pression, breath, foot, expression, slide.
- Sources de modules : les 4 générateurs du 281 (`Fg1`…`Fg4`) sont actifs (contrôle et audio), avec leurs prises CV d'attaque et de décroissance comme destinations (voir `docs/06-analyse-281.md`). Le 266 fournit deux FRV, deux QRV, deux SRV, deux S&H, l'intégrateur et quatre signaux de bruit/triangle (voir `docs/07-analyse-266.md`).

Deux cadences :

| | Évaluation | Lissage |
|---|---|---|
| contrôle | toutes les 16 périodes hôte (3 kHz à 48 kHz) | rampe linéaire par échantillon suréchantillonné : pas de zipper, pas de marche dans les CV |
| audio | à chaque échantillon suréchantillonné, quand la source est un signal audio (MO / PO triangle, sinus, carré, sortie du 259, sortie du 292, bruit du 266) **et** que la destination l'accepte (hauteur PO / MO, FM linéaire, index FM / AM, timbre, symmetry, order, lock, CV du 292) | aucun : c'est le signal lui-même, pris à l'échantillon précédent (pas de boucle algébrique) |

Une source audio vers une destination de contrôle (offset du 292, quantités de slots) est échantillonnée au bloc, comme sur l'Evolver.

Les destinations pilotées par vactrol (index FM / AM, order, CV du 292) prennent la modulation audio **une fois par échantillon hôte**. Leurs étages LED et leurs cellules sont bien plus lents que la cadence hôte (bande passante < 1 kHz), donc rien d'audible n'est perdu.

## Voix (`src/dsp/Voice.h`)

259 ou 258 → quatre canaux de 292C par voix, avec quatre sections de 281 et un 266. Chaque canal 292C a son entrée audio virtuelle, son mode, son niveau manuel, sa source CV et sa quantité CV. Les sorties actives sont sommées ; les canaux B–D ne sont pas calculés tant que leur entrée audio est Off. A reçoit l'oscillateur et le 281 A par défaut. La destination de matrice `292 Audio In` se somme à l'entrée de A. La source d'incertitude et les sections 281 sans route active sont bypassées ; les sections utilisées passent au repos après leur fin. Les horloges du 266 peuvent venir du clavier, du 281 ou des FRV. Le patch par défaut relie aussi 281 B au timbre et la vélocité au timbre. En Mono, seule la voix A reçoit les mises à jour de paramètres.

## Points ouverts

1. **Aliasing en Reference** : sans ADAA, les cellules dynamiques à x32 aliasent plus que l'ADAA à x8 au-dessus de 2 kHz de fondamentale (≈ 49–53 dB à 5 kHz). La localisation des butées dans le pas n'a gagné que 3 dB, la cause est donc ailleurs (probablement les transitions rapides de slew et de sortie de butée). Piste : ADAA sur la partie statique résiduelle, ou x64 en hors ligne.
2. **CPU et qualité** : le processeur complet en Mono coûte environ 10 % d'un cœur en Eco, 17 % en Studio et 31 % en Ultra à 48 kHz (mesure `boucla_smoke --bench`, cette machine). Le plug-in démarre en **Auto** : 1 voix → Ultra, 2–3 voix → Studio, 4–8 voix → Eco, d'après ces coûts mesurés par voix. Le choix suit le nombre de voix réglé (pas la charge instantanée), le son reste donc déterministe ; Eco, Studio et Ultra restent sélectionnables à la main. Quatre voix Ultra dépassent le délai audio (≈ 128 % d'un cœur), Auto à quatre voix ≈ 40 %. Le changement de qualité en lecture sélectionne des décimateurs préparés à l'avance, sans allocation dans le callback. Une optimisation ultérieure pourrait utiliser un chemin linéaire exact lorsque le pont du limiteur est bloqué et que les amplis ne slewent pas, avec Newton seulement près du seuil.
3. **Validation matérielle** : aucune mesure de module réel n'a encore été comparée. Premières cibles : les balayages timbre / symmetry enregistrés par A. Lanterman sur un 259, et la queue de décroissance d'un 292C.
4. **266** : le circuit est modélisé et intégré (`docs/07-analyse-266.md`). Deux écarts de panneau demandent des mesures matérielles : sortie « flat » et plage FRV.
