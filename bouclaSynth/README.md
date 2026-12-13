# Boucla (RNODE)

Synthé de percussions par **modélisation de circuits** du système Buchla 200 : oscillateur complexe **259**, lowpass gate **292C**, générateurs de fonctions **281**, source d'incertitude **266**, et premier modèle du double oscillateur **258**. Cible : percussions sombres, métalliques, organiques, industrielles. Le plug-in JUCE (VST3 / AU / autonome) possède une interface dans le style RNODE.

## État

| Étape | État |
|---|---|
| 1. Recherche, schémas | 259a, 292C, 281A et 266C 5U v1.1 : fait (`docs/01-recherche.md`) |
| 2. Analyse des circuits | 292C (`docs/02`), 259a (`docs/03`), 281A (`docs/06`), 266 (`docs/07`), 258 provisoire (`docs/08`) |
| 3. Références SPICE | `spice/run_refs.py` (ngspice) → `spice/ref/*.csv` |
| 4–5. Solveurs, modules | `src/dsp/` (C++20, double, en-têtes seuls) |
| 6. Validation | `tools/validate.cpp` → `docs/05-resultats-validation.md` (55 tests, 0 échec) |
| 7. Architecture semi-modulaire | matrice de modulation et voix (`docs/04`) |
| 8. Oscillateur 258, plug-in JUCE | premier modèle et interface RNODE fonctionnels ; forme d'onde 258 à affiner contre le circuit |
| 9. CPU | bypass des modules déconnectés ; Mono Ultra ~31–34 % d'un cœur, Studio ~17–19 %, Eco ~10–11 % sur cette machine |
| 10. Interface, presets | modes Mono/Poly/MPE, clavier et oscilloscope RNODE, 292C quad, matrice ; état sauvegardé par le DAW ; navigateur de presets à faire |

## Ce qui est modélisé

| Circuit | Modèle |
|---|---|
| 292C, commande | Ampli op + LED dans la boucle + zener, Newton sur 3 nœuds. Courant LED max 10,7 mA (TL082 en butée chargé). Écart à SPICE 0,05 µA. |
| 292C, audio | MNA sur 2 nœuds, 3 modes, C4 qui garde sa charge, valeurs du dessin B2920C. 0,17 dB d'écart à SPICE à x4. |
| Vactrol VTL5C3/2 | Modèle physique à deux porteurs (Najnudel, DAFx-23). Attaque rapide, relâchement lent, **mémoire** (rafales ≠ frappes isolées). Couplage optique ré-identifié sur la fiche (1,25 dB max). |
| 259, oscillateurs | Rampes exactes, retard du comparateur LM311 (compression dans l'aigu), asymétrie résiduelle, phase lock, polyBLEP / polyBLAMP à l'instant exact. |
| 259, timbre | 5 cellules CA3160 (idéales + ADAA, ou macromodèle dynamique), **sommateurs TL082 réels** (leur bande passante change le son de ±3 % à 30 %), limiteur pont + zener avec mémoire, liaison 10 µF (respiration de la sortie). 0,7–2,6 % d'écart à SPICE en Reference. |
| 259, order / FM / AM | Paire différentielle + vactrols E / F, index par vactrols. |
| 281, générateurs de fonctions | 4 sections : convertisseur expo PNP étalonné (10 s en butée), intégrateur CA3080 (tanh) + IC1a gain 47 (sommet 10,2128 V), comparateurs de déclenchement / fin, bascule CD4001, impulsion de fin C2. Modes transient / sustain / cycle ; reproduit le défaut 15/7,5 V. 1,4–5 mV RMS d'écart à SPICE. |
| 266, source d'incertitude | Bruit MM5837 et réseau à trois sorties, triangle bruité, deux FRV à vactrols, QRV et SRV à registres CMOS, double échantillonneur et intégrateur. Références SPICE et tests de registre dans `docs/07-analyse-266.md`. Deux divergences du panneau restent à mesurer sur le matériel : pente de la sortie « flat » et plage de cadence FRV. |
| 258, double oscillateur | Deux cœurs triangle, réponse 1,2 V/oct et FM linéaire couplée en alternatif. Le façonnage sinus vers dent de scie / carré est encore une approximation provisoire, sans validation transistor par transistor. |
| Matrice | Routages MIDI fixes à la façon de l'Evolver (vélocité, wheel, pression, **breath CC2**, **foot CC4**, expression, slide), 8 slots, cadence contrôle avec rampes, **cadence audio** pour les oscillateurs vers hauteur, FM, timbre, symmetry, order, CV du LPG. |

Le 266 est disponible dans chaque voix : sorties aléatoires dans la matrice, horloges clavier/281/FRV, CV de ses sous-modules et injection du bruit dans le 292C. Il est bypassé tant qu'aucune route ne l'utilise. Les hypothèses et limites sont indiquées dans `docs/02`, `docs/03`, `docs/06` et `docs/07`.

## Modes qualité

Eco (x2 à 48 kHz), Studio (x4), Ultra (x8, décimateur > 120 dB), Reference (x32, CA3160 dynamiques, hors ligne). Le plug-in démarre en **Auto** : Ultra pour une voix, Studio pour 2–3 voix, Eco pour 4–8 voix (selon le nombre de voix réglé, pas la charge instantanée, pour un son déterministe). À 96 kHz, ces rapports deviennent x1, x2 et x4 pour limiter la cadence interne. Eco sacrifie un peu la précision dans l'extrême aigu du 292C (voir `docs/04`). Le 266 et les sections 281 débranchées ne sont pas calculés ; les sections utilisées passent au repos quand leur fonction est terminée. Le choix de qualité prend effet immédiatement, y compris pendant une note.

Mesure du **processeur complet**, commande `boucla_smoke --bench`, sur cette machine en Release :

| Cadence hôte | Mono Eco | Mono Studio | Mono Ultra |
|---|---:|---:|---:|
| 48 kHz | ~10 % | ~17 % | ~31 % (pire bloc : 38 % du délai) |
| 96 kHz | ~11 % | ~19 % | ~34 % (pire bloc : 47 % du délai) |

Ces valeurs sont mesurées sur cette machine, en Release. Ultra avec quatre voix dépasse le délai audio (≈ 128 % d'un cœur) ; Auto à quatre voix ≈ 40 %.

Sur le patch clavier initial, le 281 B ouvre le timbre pendant une décroissance plus longue (valeur par défaut 0,45). La queue du 292C est atténuée progressivement après la fin du 281 A, jusqu'au silence avant la libération de la voix. Cette fermeture de la queue est un choix de jeu du plug-in ; le modèle de cellule du 292C lui-même reste inchangé. Une nouvelle note après le relâchement repart avec des états de modulation propres tout en conservant la mémoire acoustique du vactrol.

## Build et outils

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j8
python3 spice/run_refs.py            # régénère les références SPICE (ngspice requis ; ou : control ac dc tran)
./build/boucla_validate .            # 55 tests, écrit docs/05-resultats-validation.md
./build/boucla_render out/ 0         # sons de démonstration WAV (0 Studio, 1 Ultra, 2 Reference)
cmake --build build --target BouclaPlugin_Standalone BouclaPlugin_VST3 BouclaPlugin_AU
build/boucla_smoke_artefacts/Release/boucla_smoke out/boucla-ui.png
build/boucla_vst3_check_artefacts/Release/boucla_vst3_check   # charge le .vst3 installé comme un DAW
```

Sur macOS, les formats compilés restent dans `build/BouclaPlugin_artefacts/Release/`. Pour les rendre visibles dans les logiciels audio :

```sh
codesign --force --deep --sign - build/BouclaPlugin_artefacts/Release/AU/Boucla.component
codesign --force --deep --sign - build/BouclaPlugin_artefacts/Release/VST3/Boucla.vst3
ditto build/BouclaPlugin_artefacts/Release/VST3/Boucla.vst3 "$HOME/Library/Audio/Plug-Ins/VST3/Boucla.vst3"
ditto build/BouclaPlugin_artefacts/Release/AU/Boucla.component "$HOME/Library/Audio/Plug-Ins/Components/Boucla.component"
auval -v aumu Bcl1 Rnod
```

Relancer ensuite le logiciel audio ou lancer son analyse des plug-ins. Le composant AU apparaît sous **RNODE: Boucla** dans la catégorie Instruments.

Les WAV ne sont pas versionnés (`.gitignore` de la suite).
Le rendu inclut `voice_266_uncertainty_q0.wav` : bruit dans l'entrée audio du 292C, FRV sur la hauteur, QRV sur le timbre et SRV sur la symétrie. Le test `boucla_smoke` vérifie le son 258/259, Mono/Poly/MPE, le clavier, un canal 292C supplémentaire, la sauvegarde d'état et produit cinq captures de l'interface (quatre pages et la fenêtre réduite à 80 %). `boucla_vst3_check` charge le `.vst3` par l'hôte VST3 de JUCE : 44,1/48/96 kHz, blocs de 1 à 2048, silence après relâchement, sauvegarde/restauration dans une seconde instance, automation aléatoire de tous les paramètres, éditeur redimensionnable.

L'interface propose les onglets **Synth** (259, 258, 292C quad, voix/qualité), **Modulation** (281 A–D et 266), **Patch Matrix** et **Play / MIDI**. La fenêtre se redimensionne de 60 à 160 % à proportions fixes, comme les autres instruments RNODE. Le clavier utilise le même étalement et les mêmes couleurs que l'Evolver RNODE ; l'écran affiche la sortie audio réelle. Mono offre les priorités Low/High/Last avec ou sans redéclenchement. Poly et MPE utilisent 1 à 8 voix ; MPE attribue les canaux 2–16 aux notes avec bend, pression et slide CC74 par canal. Sustain CC64, glissé et reprise de note tenue sont gérés.

Le 292C expose quatre canaux A–D : **Audio In**, **Mode** (Gate = niveau ; Lowpass = brillance ; Both = les deux), **Manual Level** (ouverture permanente), **CV Input** et **CV Amount**. La quantité CV et le sélecteur de source audio sont des câbles/atténuateurs virtuels du plug-in ; le module matériel a une prise audio et une prise CV par canal. **Output** (−60 à +12 dB, Off en butée basse) est un niveau de mixeur virtuel après chaque canal, lissé sur 10 ms : dans un système Buchla, les sorties du 292C passent par un mixeur. Il sert notamment à rattraper le mode Gate, plus discret que Lowpass/Both : en Gate, R16 10 kΩ forme un diviseur avec les cellules (vrai VCA), alors qu'en Lowpass seule R26 4,7 MΩ charge la sortie et la fondamentale passe presque entière. Mesure sur la frappe par défaut : Gate ≈ 10 dB plus bas en moyenne sur 600 ms, 2,6 dB plus bas en crête ; porte grande ouverte, Gate est au contraire +2,3 dB (gain 2 de l'ampli 7). A reçoit l'oscillateur et le 281 A par défaut ; B–D sont éteints jusqu'au choix d'une entrée audio. Leurs sorties sont sommées. Les huit routages de la matrice restent disponibles et tous les paramètres sont sauvegardés avec le projet hôte.

## Licence

AGPL-3.0, comme le reste de la suite.
