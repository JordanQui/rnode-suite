# 3. Analyse du 259a

Code : `src/dsp/Osc259.h`, `src/dsp/Timbre259.h`, `src/dsp/Cwg259.h`. Références SPICE : `timbre_dc`, `timbre_tran` dans `spice/run_refs.py`.

## Cœurs d'oscillateur (PO et MO, B2590-1A / 2A)

Topologie : convertisseur exponentiel (paire appariée AD811, compensation thermique Q81) → courant I ; paire commutée (2N3565 Q7 / Q8) qui envoie I directement dans l'intégrateur, ou à travers le miroir AD821. Le condensateur (C20 4700 pF polycarbonate dans le PO) rampe donc à +I/C ou −I'/C. Le comparateur LM311 (IC22) inverse l'aiguillage au seuil. Triangle = sortie de l'intégrateur, carré = sortie du comparateur, sinus = triangle passé dans un conformateur à JFET.

Modèle, en temps continu, exact par échantillon :

- rampes linéaires par morceaux, **instants d'événement résolus analytiquement** ;
- **retard du comparateur** (LM311 : 200 ns typ.) : la rampe dépasse le seuil, la période s'allonge de 4·td. D'où une compression de fréquence dans l'aigu, mesurée : −13,5 cents à 9,8 kHz, exactement la valeur théorique ;
- écart de pente montée / descente (miroir de courant, réglé par le trimmer « symmetry » R135 : résidu tiré à ±0,4 %) ;
- **phase lock** : injecté dans le seuil du comparateur ;
- limitation de bande : **polyBLAMP** sur les coins du triangle, **polyBLEP** sur les fronts du carré, placés à l'instant fractionnaire exact (un échantillon de latence). Mesuré à x1 (96 kHz) : triangle 82–96 dB de rapport signal/aliasing, carré 57–60 dB, 91–97 dB à x4.

Comportemental (pas de valeur fiable sur les dessins) : crête du triangle 2,5 V, carré ±4,29 V (marqué sur B2590-2A), MO ±2 V (étalonnage documenté), courbe du conformateur sinus (tanh calibré), 1,2 V/oct (étalonnage documenté).

## Circuit timbre (B2590-3A)

### Cellules de repli

Cinq cellules (IC36-40, CA3160 sur ±6 V, compensation supplémentaire 47 pF chacune), en parallèle avec un trajet direct. Cellule k : Vin −R1→ Vk ←R2− sortie de l'ampli, Vk −R3→ nœud de sommation. L'ampli en inverseur, avec R2 comme seule contre-réaction, tient Vk à 0 V (zone morte) jusqu'à ce que sa sortie touche un rail ; ensuite Vk suit Vin. Valeurs du dessin, identiques à la table 1 d'Esqueda et al.

Deux modèles :

- **statique** (Studio, Ultra) : ampli idéal qui écrête au rail, fonction linéaire par morceaux exacte, anti-aliasing par **antidérivée du premier ordre (ADAA)** sur toute la partie sans mémoire. Le chemin sinus latéral (C22A) reçoit le même retard d'un demi-échantillon.
- **dynamique** (Reference) : macromodèle d'ampli op par cellule, dw/dt = SR·tanh(ωt·vd / SR) − (ωt / A)·w, avec butée aux rails. Intégration trapézoïdale implicite (Newton), **instants d'entrée et de sortie de butée localisés dans le pas** (pas scindé). CA3160 avec 47 pF : ωt = 2π·1,6 MHz, SR = 3,9 V/µs (**estimation** : la fiche donne ces valeurs sans compensation externe).

### Sommateurs : les amplis op réels comptent

IC31B (bas) somme les cellules 4-5, Vin (R220 240 k) et le sinus via C22A 100 pF + R220A 10 k, avec R242 24,9 k en contre-réaction : sortie V7. IC31A (haut) somme les cellules 1-3 et V7 (via R243 24,9 k + 10 µF). Sa contre-réaction est R245 1,2 MΩ ∥ C84 100 pF (intégrateur à 1,33 kHz) ∥ un pont de 4 diodes autour d'une zener 1N5228 prépolarisée à ≈ 13 µA par R245A/B (1 MΩ vers ±15 V) et C24A 50 nF.

Découvert pendant la validation : **une masse virtuelle idéale est fausse ici**. Le sommateur haut a un gain de bruit ≈ 100 (1,2 MΩ face à ≈ 10 kΩ de sources). Avec un TL082 à 3 MHz, son gain de boucle ne vaut que ≈ 30 à 1 kHz et ≈ 3 à 10 kHz. Avec un ampli idéal, l'écart à SPICE était de 3 % en petit signal à 1 kHz, et de 30 % à 1 kHz / 5 V, un cas où les deux chemins s'annulent en partie. Les deux sommateurs sont donc modélisés avec le macromodèle TL082 (GBW, slew, rails, Rout), **dans tous les modes** :

- sommateur haut : 5 inconnues (nœud de sommation, sortie, deux nœuds du pont, état interne de l'ampli), Newton avec jacobien analytique ;
- sommateur bas : 3 inconnues ;
- branches R-C série (C22A, C10) en équivalents de Norton de leur compagnon trapézoïdal ; sources vues du nœud de sommation par leur conductance de Norton (exacte pour les cellules dynamiques, zone morte pour les statiques) ;
- l'état interne des amplis des sommateurs est intégré en **Euler implicite** (L-stable). Quand le pont conduit, la boucle se ferme avec un gain de bruit ≈ 1, ωt·dt ≫ 1, et le trapèze sonnerait à Nyquist. Mesuré : le choix Euler implicite / trapèze ne change pas l'écart à SPICE à x64.

### Limiteur et liaison 10 µF

- Le **pont + zener** est actif dès ≈ 2 V de sortie ; C24A (τ = 50 ms) lui donne une mémoire. Modèle zener calé sur la fiche 1N5228B (Zzt ≤ 23 Ω à 20 mA, Zzk ≤ 1900 Ω à 0,25 mA) ; diodes de pont : modèle 1N4148 (type non marqué sur le dessin).
- **R243 + 10 µF** : passe-haut de 0,25 s sur V7, et le gain RF2 / R243 = 48 transforme quelques mV sur C10 en ≈ 1 V d'offset de sortie. Toute asymétrie du repli (symmetry, tolérances) fait donc « respirer » la sortie pendant ≈ 1 s après un changement. Le comportement est réel. Il impose aussi que l'oscillateur tourne en continu, comme sur le module (le LPG le coupe), plutôt que d'être redémarré à chaque note.

### Écart au circuit (SPICE, mêmes lois de composants)

| Cas | Statique + ADAA | Dynamique |
|---|---|---|
| 100 Hz, 5 V | 0,66 % | 0,74 % |
| 1 kHz, 5 V | 8,1 % (16 mV RMS sur 200 mV) | 2,6 % (5,1 mV) |
| 1 kHz, 9 V | 3,4 % | 1,0 % |
| Tensions des cellules en DC | 0,08 mV max | — |
| Sortie DC complète (limiteur inclus) | 1,5 mV max | — |

L'écart du modèle statique à 1 kHz mesure ce que coûte l'hypothèse « CA3160 idéal » : c'est la différence de fidélité entre Ultra et Reference.

## Order, AM, FM (B2590-4A)

- **Order** : paire différentielle Q12 / Q13 (2N3565, émetteurs à −15 V par R260 / R262 4,7 k, reliés par R261 220 Ω) résolue par Newton. Ses courants de collecteur alimentent les LED des vactrols E et F, qui fondent le trajet sinus (IC30) et le trajet replié (IC31).
- **FM** : MO → cellule du vactrol d'index → nœud de sommation du convertisseur expo (étage inverseur 3,9 k). Option FM linéaire (extension, absente du module).
- **AM** : MO module la sortie, profondeur par vactrol.
- **Comportemental** : courant LED en fonction des CV d'index (0–10 V → 0–12 mA), gain d'appoint de l'étage IC33 (2,9), échelle de l'AM.

## Approximations (liste complète)

| Élément | Statut |
|---|---|
| Cœurs triangle, comparateur, retard | circuit (équations exactes des rampes), td de la fiche LM311 |
| Conformateur sinus JFET | comportemental (tanh calibré) |
| Cellules de repli | circuit ; ampli idéal (statique) ou macromodèle (dynamique, bande passante estimée) |
| Sommateurs, limiteur, C10, C22A, C84 | circuit, macromodèle TL082 |
| Diodes du pont | type supposé (1N4148) |
| Order (paire différentielle + vactrols) | circuit |
| Index FM / AM, gain IC33 | comportemental |
| Tolérances | 1 % / 5 % / 10 % selon le dessin, résidus de réglage tirés (graine par voix) |
