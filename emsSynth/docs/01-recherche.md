# 1. Recherche : schémas, révision retenue, données constructeur

Les schémas et le manuel cités ici sont des documents tiers. Ils ne sont **pas** copiés dans le dépôt (dépôt public, `*.pdf` ignoré par la suite). On donne les références et ce qu'on en a tiré.

## Source principale

**EMS, « Synthi-AKS Circuit Diagrams and Layouts » + « Service Manual Synthi A / VCS3, DK1/2 keyboard, KS sequencer »** (compilé par Electronic Music Studios, Trendeal Vean, Cornwall ; diffusé aux États-Unis par EMS Williamsburg MA). Scan de 88 pages (PFU ScanSnap, 600 dpi, 2008), hébergé par Audiofanzine :
https://medias.audiofanzine.com/files/ems-synthi-aks-service-manual-481665.pdf

Le recueil contient trois jeux de dessins de la même famille de cartes :

| Pages du scan | Jeu | Contenu |
|---|---|---|
| 2–18 | Description du KS (texte) | horloge d'adresse, clavier tactile, mémoire courte, DAC temps réel, Record/Play, registres 256 × 6 bits, skip, DAC mémoire, transposition |
| 19 | AKS Patch Sheet | matrice 16 × 16 : lignes 1–16 (sources), colonnes A–P (destinations) |
| 20–32 | **Dessins Synthi AKS** (jeu « AKS ») | cartes A, B, C + implantations (valeurs de toutes les résistances de la carte C, p. 29) |
| 34–62 | **Manuel de service Synthi A / VCS3** | spécifications (p. 38–39), types de semi-conducteurs (p. 36), et pour chaque module : schéma annoté (tensions mesurées, Vp des FET, notes d'atelier) + procédure d'alignement |
| 63–66, 78–79 | Clavier dynamique DK1/DK2 | hors périmètre (le KS est le clavier de l'AKS) |
| 67–77 | Dessins VCS3 « ISS.2 / CCT n » et « 1553 / CCT 5 » | dessins propres, utilisés **seulement** pour lever une ambiguïté de tracé là où la topologie est identique |
| 80–88 | KS, dessin **102/12** « Touch Keyboard, used on Synthi KS » + implantations | logique TTL, DAC, sorties |

## Révision retenue

**Synthi A / AKS**, telle que décrite par les pages 20–32 (dessins AKS) et 41–62 (mêmes dessins annotés dans le manuel de service), avec le KS du dessin 102/12.

Raisons :

- c'est le seul jeu étiqueté AKS ;
- le manuel de service porte, sur les mêmes dessins, des **tensions mesurées** (filtre : 7,5 V en sortie de Q23, 4,75 / 4,6 V sur les collecteurs de la paire, 1,75 V sur la base de Q25…), les Vp acceptables des FET (Q26 : 2,5–3,5 V ; Q45 : 3,5–4,0 V ; Q48 : 2,5–3,0 V) et des procédures d'alignement chiffrées. Ce sont les seules données « matériel » disponibles : elles servent de cibles de validation (voir 05) ;
- la carte A de l'AKS diffère de celle du VCS3 Mk1 : sorties à **741 + paire complémentaire germanium AC176K / AC153K** (p. 20 et 43), alors que le dessin VCS3 ISS.2 CCT 2 (p. 76) utilise un ampli intégré (IC2/IC3). Hinton Instruments confirme que « Board A was changed on the Synthi VCS3 MkII and Synthi AKS » (alimentation renforcée, autres amplis de sortie).

Différences relevées entre le jeu AKS / Synthi A et les dessins VCS3 (on garde **AKS**) :

| Point | VCS3 ISS.2 | Synthi A / AKS (retenu) |
|---|---|---|
| Osc 2, condensateur d'intégration C65 | 47 nF | 15 nF |
| Osc 2, R225 | 12 kΩ | 15 kΩ |
| Osc 2, R227 | 15 kΩ | 27 kΩ |
| Osc 1/2, diode anti-saturation sur le PNP du commutateur (D31 / D42) | présente | absente |
| Osc 2, polarisation de l'expo | R210 vers 0 V | R300 220 kΩ vers +12 V |
| Filtre, C37 | 80 µF | 100 µF 12 V (p. 49) |
| Sorties, amplis | IC2 / IC3 | 741 + AC176K / AC153K |
| Modulateur en anneau, paire basse Q34/Q35 | 2C746 | BC169C appairés ou TAB101 ; « 2C746 used on later models » (p. 52) |

Le manuel indique en tête de presque chaque page « ALL 2N5172 NOW BC169C » : les NPN petits signaux 2N5172 ont été remplacés en production par des BC169C. On modélise donc les NPN marqués 2N5172 avec les paramètres du BC169C (famille BC549C), voir 03.

## Types de composants (p. 36)

« Transistor types used in our machines have varied from time to time. The following types are the most widely used » :

| Rôle | Types |
|---|---|
| NPN silicium | BC169C, 2N5172 |
| PNP silicium | BC258B, 2N4288 |
| NPN rapide | ME9002, 2N706 |
| FET | 2N5163 (canal N), 2N5461 (canal P) |
| Diodes | DK10 (germanium petit signal), 1N4148 / 1N914 |
| Paires appairées | 2C746 (expo des oscillateurs, paire du modulateur) |
| Sorties | AC176K (NPN Ge), AC153K (PNP Ge), 741 |

Alimentations : **+12 V** régulé (PR2) et **−9 V** (PR1), « the −9 V rail is parasitic on the +12 V supply » (p. 42).

## Spécifications constructeur (p. 38–39)

| Module | Donnée |
|---|---|
| Oscillateur 1 | 1 Hz–10 kHz (cadran) ; sinus 2 V c-c (avec réglage de forme), dent de scie 2 V c-c ; **0,32 V/octave** |
| Oscillateur 2 | 1 Hz–10 kHz ; triangle / dent de scie 3 V c-c, carré / impulsion 2 V c-c ; 0,32 V/octave |
| Oscillateur 3 | 0,025 Hz (40 s de période) – 500 Hz ; mêmes formes que l'osc 2 ; **0,26 V/octave** |
| Bruit | 3 V c-c, blanc et coloré |
| Filtre / oscillateur | 5 Hz–10 kHz (cadran) ; 18 dB/octave ; Q jusqu'à 20 ; **0,2 V/octave** |
| Modulateur en anneau | entrée 1,5 V c-c max ; sortie 6 V c-c max ; réjection des entrées −50 dB (1,5 V c-c) |
| Générateur d'enveloppe | Attack 2 ms–1 s ; On 0–2,5 s ; Decay 3 ms–15 s ; Off 10 ms–5 s (+ position Off) ; sortie trapèze ±3 V ; Decay 0,4 V/octave |
| Réverbération | 2 s max ; sortie 5 V c-c ; mix VC −2 V = 0 %, +2 V = 100 % |
| Joystick | 2 × ±1,5 V continu |
| Entrées | 1,8 V (haut niveau) ; 5 mV (micro) ; 50 kΩ |
| Sorties | 2 V c-c sur 500 Ω (pan) ; 10 V c-c sur 50 Ω ; 5 V continu sur 10 kΩ ; VC niveau 15 dB/V |
| Sortie de contrôle | 15 V continu max sur 10 kΩ |

## Données d'alignement (p. 42–62) : cibles de validation

| Module | Donnée du manuel |
|---|---|
| Osc 1 | vernier 6 → 261 Hz (PR15), vernier 8 → 2088 Hz (3 octaves pour 2 divisions) ; sinus ≈ 1,5 V c-c, rampe ≈ 1,5 V c-c ; « Ramp shape is not controllable » ; bon sinus vers 5 sur le réglage de forme |
| Osc 2 | vernier 6 → 261 Hz (PR19), 8 → 2088 Hz, 10 → ≥ 10 kHz ; impulsion 2 V c-c, rampe 3,5 V ; « Osc 2 and 3 waveforms are not symmetrical with respect to zero volts » ; suivi osc 1 / osc 2 de 261 Hz à 2 kHz à ≤ 3 battements/s |
| Osc 3 | vernier 8 → 63 Hz (PR21), 10 → 500 Hz, 0 → période > 20 s ; triangle et carré à 5 sur la forme ; rampe 6 V c-c / impulsion 5 V c-c aux extrêmes (croquis) |
| Filtre | Response 10 : auto-oscillation ≈ 1,5 V c-c, « reasonably sinusoidal especially when only just oscillating » ; ne doit osciller qu'au-dessus de 5 ; plage ≈ 10 Hz–12 kHz ; 261 Hz à F = 5 (PR6) ; bruit < 5 mV c-c ; « R288 = 1 MΩ stops filter latching-up » ; distorsion due aux diodes (on les trie) |
| Enveloppe | réglages 0.0.0.0 : le trapèze oscille à ≈ 90 % de sa fréquence max (PR12) ; 0.10.0.10 : On ≈ 5 s (min 4 s) par Attack, 2,5 s en recyclage auto ; 0.0.10.5 : Decay > 15 s puis recyclage ; Off à 7–10 : pas de recyclage ; fuite du signal ≤ 5 mV c-c ; Vp de Q45 « critique » (3,5–4,0 V) |
| Modulateur | entrée 1,5 V c-c à 261 Hz : fuite ≤ 10 mV c-c (≈ 60 dB) ; PR9 / PR8 : 2ᵉ harmonique, PR10 / PR11 : fondamentale ; « Input A drifts quite a bit » |
| Entrées | gain 2 (haut niveau), 100 (micro, source 470 Ω) |
| Sorties | fuite ≤ 5 mV c-c (PR4, PR5) ; ≥ 2,5 V c-c avant écrêtage ; suivi des niveaux à 20 % (FET Q14 / Q18 appairés) ; décalage HP 1,8 V ± 10 % |
| Réverbération | « Reverb amplifier should clip symmetrically » ; sec à Mix 0, réverbération progressive à partir de 2 (PR3) |
| Bruit | 3 V c-c avec PR22 à mi-course ; diodes « lumpy or crackly » rejetées |

## Matrice (p. 19)

Lignes (sources) : 1 sortie 1, 2 sortie 2, 3 osc 1 (sinus + rampe sommés), 4 osc 2 (sommé), 5 osc 3 carré, 6 osc 3 triangle, 7 bruit, 8 entrée 1, 9 entrée 2, 10 filtre, 11 trapèze, 12 signal d'enveloppe, 13 modulateur, 14 réverbération, 15 joystick horizontal, 16 joystick vertical. Dans le plugin, les lignes 14 (réverbération), 15 et 16 (joystick) sont hors périmètre ; les lignes 15 et 16 portent les sources MIDI.

Colonnes (destinations) : A sortie 1, B mètre, C sortie 2, D entrée de l'enveloppe, E modulateur A, F modulateur B, G réverbération, H filtre (entrées signal) ; I, J, K fréquence osc 1, 2, 3, L decay, M mix de réverbération, N fréquence du filtre, O, P niveau des sorties 1, 2 (entrées de contrôle).

Les fiches contiennent une résistance : **2,7 kΩ 5 %** (fiches standard), **2,7 kΩ 2 %** (fiches rouges « precision ») d'après Hinton Instruments (https://hinton-instruments.co.uk/ems/essential.html). Le manuel parle de « specially matched 2K7 pins for tracking tests » (p. 58). Les colonnes ne sont **pas** des masses virtuelles : chaque colonne est un nœud résistif d'entrée (p. ex. R179 12 kΩ vers la base de Q59 pour l'osc 1). Hinton : « The TC resistor forms part of a potential divider with a 12k input resistor plus a 2.7k pin resistor ». Plusieurs fiches sur une colonne se chargent donc mutuellement : c'est modélisé (voir 04).

## Clavier / séquenceur KS (p. 2–18, dessin 102/12) — hors périmètre depuis le 2026-12-05 (décision de l'utilisateur)

- 30 touches capacitives (2½ octaves) balayées par trois multiplexeurs SN74150 sur une horloge d'adresse ; balayage ≈ 100 µs ; la note **la plus haute** gagne ;
- mémoire courte (bascules D) → DAC temps réel 5 bits (R49 62 kΩ, R50 30 kΩ, R51 15 kΩ, R52 7,5 kΩ, R53 / R54 7,5 kΩ, 1 %) + 741 ; réglage d'écartement (« spread ») ;
- séquenceur : registres à décalage MOS **MF50052T** (ou MF71CA), mot de 6 bits (5 bits de note + déclenchement d'enveloppe), **256 pas** ; horloge lente variable, horloge rapide « skip » qui saute les cases vides ; débordement → « buzz » et départ n'importe où ;
- pads Record / Play / Random / transposition (1 demi-ton, 2, 4, 7 : la somme 1 + 4 + 7 donne l'octave) ; la transposition agit seulement sur le DAC mémoire, en temps réel, et n'est pas enregistrée ;
- défaut de conception documenté : le pad Random peut tirer le code 11111 (« skip ») avec une chance sur 32, ce qui remet le mètre à zéro et corrompt la mémoire ;
- sorties : DAC temps réel vers l'entrée 1 par le cordon ombilical (100 kΩ « in umbilical cord » : gain ×1 de l'ampli d'entrée, Hinton) ; DAC mémoire avec écartement séparé ; dynamique (cristal piézo, temps réel seulement) ; déclenchement d'enveloppe (temps réel ou mémoire).

## Littérature (vérifications croisées)

- M. Civolani, F. Fontana, « A nonlinear digital model of the EMS VCS3 voltage-controlled filter », DAFx-08 — https://dafx.de/paper-archive/2008/papers/dafx08_06.pdf. Échelle de diodes 1N4148 (η = 1,836 donné par les auteurs), trois diodes « pull-up » par branche, paire différentielle d'entrée, quatre condensateurs. Leur figure 1 est un schéma redessiné avec un ampli op « U1 » dans la contre-réaction ; **le dessin EMS de l'AKS utilise un ampli différentiel discret (Q27–Q31) et un JFET (Q26)** : on suit le dessin.
- F. Fontana, M. Civolani, « Modeling of the EMS VCS3 voltage-controlled filter as a nonlinear filter network », IEEE TASLP 18(4), 2010 (référence, non relue ici).
- R. Hoffmann-Burchardi, « Asymmetries make the difference: a nonlinear model of transistor-based analog ring modulators », DAFx-09 (étudie le modulateur VCS3 ; PDF introuvable à l'adresse de l'archive, non exploité).
- Hinton Instruments, « A Guide to EMS » : https://hinton-instruments.co.uk/ems/essential.html et https://www.hinton-instruments.co.uk/ems/emsmisc.html (fiches, R176 / R209 1 kΩ 2 % oxyde métallique et R244 1 kΩ 5 % carbone pour la compensation thermique des expos, paire Q59/Q60, KS et entrées).

## Ce qui manque (et n'est donc pas inventé)

- **Paramètres SPICE des transistors d'époque** (2N5172, 2N4288, ME9002, 2C746, TAB101, AC176K/AC153K, 2N5163, 2N5461, DK10) : aucune fiche n'en donne un modèle complet. On utilise des modèles publiés de composants équivalents (BC549C / BC559C, 2N706, 1N4148, 2N5457 / 2N5460…) en le déclarant (03), et les dispersions de fabrication (Vp des FET annotées sur le manuel) bornent les tolérances.
- **Ressort de réverbération** (sans objet : la réverbération est hors périmètre depuis le 2026-12-05) : le dessin montre seulement « Reverberation unit » avec transducteurs d'entrée et de sortie, sans référence. Le modèle physique utilisera des paramètres de ressort de type Accutronics à deux ressorts, **déclarés comme hypothèse** (07).
- **Joystick** : sans objet (hors périmètre depuis le 2026-12-05).
- **Orientation des potentiomètres** : déduite des procédures d'alignement (p. ex. « Response on 10 → oscillation »), signalée à chaque fois.
- Tous les écarts de lecture (traits peu lisibles sur le scan) sont listés dans 02 avec le dessin de recoupement utilisé.
