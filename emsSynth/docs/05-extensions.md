# 05 — Extensions au-delà de l'AKS

Décision du 2026-12-06. La banque d'usine faite sur l'AKS seul a été jugée trop étroite : chaque son était un ping de filtre (presque une sinusoïde) ou une bouffée de bruit. Trois extensions sont donc ajoutées :

- une **matrice étendue** ;
- des **modules du Synthi 100** ;
- un **étage d'effets**.

Le cœur AKS modélisé ne change pas : panneau, matrice 16 × 13, profils, validations ngspice.

## Ce qui est EMS et ce qui ne l'est pas

| Catégorie | Modules | Statut |
|---|---|---|
| Cœur AKS | oscillateurs 1–3, bruit, filtre, enveloppe, anneau, entrées, sorties, matrice 16 × 13 | modèles de composants validés contre ngspice (docs/02, docs/03) |
| Complément Synthi 100 | oscillateurs 4 (type osc 1), 5 (type osc 2), 6 (type osc 3), filtre 2, enveloppes 2 et 3, anneau 2, bruit 2 | **mêmes modèles validés**, nouvelles instances, tirages de profil propres (H-S100-1) |
| Synthi 100, sans schéma | passe-haut résonant, 2 limiteurs de pente | modèles fonctionnels, **non EMS** (H-EXT1) |
| Ajouts libres | aléatoire (échantillonneur-bloqueur), résonateur en peigne, replieur d'onde, saturation de sortie, fiches potard, lignes Breath / Foot / Gate / Velocity | **non EMS** (H-EXT1) |

**H-S100-1.** Le Synthi 100 réunit 12 oscillateurs, 8 filtres (4 passe-bas, 4 passe-haut), 3 générateurs d'enveloppe trapézoïdaux, 3 modulateurs en anneau, 2 bruits, 3 limiteurs de pente, un banc de filtres d'octave et deux matrices 60 × 60 de fiches à 10 kΩ (Hinton).
- Aucun schéma du Synthi 100 n'a été trouvé.
- On suppose que ses oscillateurs, passe-bas, enveloppes, anneaux et bruits sont les circuits du VCS3 / AKS. Le constructeur et la littérature les présentent comme la même famille.
- Les passe-haut, limiteurs de pente et le banc d'octaves n'ont pas de circuit connu : ils sont modélisés de façon fonctionnelle et marqués non EMS.

## Une seule matrice étendue (37 lignes × 43 colonnes)

Le Synthi 100 sépare matrice audio et matrice de contrôle. Ici, tout est **un seul réseau résistif**, résolu comme celui de l'AKS (Gauss-Jordan sur les lignes et colonnes fichées seulement) :

- **Lignes 1–16** : celles de l'AKS. **17–33** : sorties des modules ajoutés (osc 4–6, bruit 2, filtre 2, passe-haut, trapèzes et signaux des enveloppes 2 et 3, anneau 2, limiteurs, aléatoire, peigne, replieur). **34–37** : sources MIDI, 0 à +3 V comme la molette et l'aftertouch de l'AKS :
  - 34 **Velocity** (tenue depuis le note-on) ;
  - 35 **Gate** (+3 V tant qu'une touche est enfoncée) ;
  - 36 **Breath** (CC2) et 37 **Foot** (CC4), pour piloter des macros depuis des potards MIDI (décision du 2026-12-06).
- **Colonnes A–P** : celles de l'AKS. **14–43** : entrées audio des modules ajoutés, fréquences (suivies par KEY), temps des enveloppes 2 et 3, puis des **colonnes de contrôle** que l'AKS n'a pas : forme des oscillateurs, Response des filtres, couleur du bruit, réaction du peigne, gain du replieur, vitesse de l'aléatoire.
- **Fiches** : celles de l'AKS partout (blanches 2,7 kΩ 5 %, rouges 2,7 kΩ 2 % « precision »). Les colonnes S100 reprennent les impédances mesurées des colonnes AKS du même type ; les colonnes de contrôle chargent 10 kΩ (H-EXT2).
- **Échelle des colonnes de contrôle (H-EXT2)** : 1 V déplace le cadran visé d'une division, inversé comme sur les colonnes de l'AKS (une tension positive baisse le cadran : une fiche potard négative le monte). Les colonnes de fréquence ajoutées gardent la loi de leur circuit, comme I, J, K et N.

### Fiches potard (non EMS)

En plus des fiches blanche et rouge, une **fiche potard** porte une quantité de −1 à +1 (0,5 par défaut) :
- elle est **tamponnée** : elle injecte k × (tension de la ligne) dans la colonne sans charger la ligne ;
- 0 = fiche ouverte ; une valeur négative inverse la modulation ;
- sur une colonne de fréquence, la quantité règle aussi le suivi de KEY (1 = une octave par octave).

Interface : clic droit pour ajouter ou retirer une fiche ; clic pour passer de blanche à rouge puis potard ; glisser verticalement règle la quantité (Maj = fin, Alt-clic = 50 %).

### État

Les fiches ne sont plus des paramètres du DAW (plus de 1 500 positions) : elles sont dans l'état du plug-in et dans les presets. Les cadrans, eux, restent automatisables. Le bloc AKS (16 × 13) garde ses paramètres d'hôte.

## Déclenchement des enveloppes

Chaque enveloppe a son mode : Off, Key Held ou One Shot. La note déclenche les modes Key Held et One Shot, avec le même appui de 3 ms que l'enveloppe 1 (H-MIDI3). Une enveloppe en Off ne part que par son propre cycle ou par la matrice.

## Étage d'effets (non EMS)

En sortie des canaux, après décimation, à la fréquence de l'hôte : une **saturation** asymétrique (Drive, Bias).

Ni réverbération ni delay (décisions du 2026-12-05 et du 2026-12-06).

Le résonateur en peigne et le replieur d'onde ne sont **pas** des effets de sortie : ce sont des modules de la matrice audio, avec une entrée et une sortie. On peut les mettre dans une boucle, les accorder par KEY, ou en sortir pour aller vers le filtre.

## Banque (deuxième banque, 2026-12-06)

Décisions de l'utilisateur :
- pas de kick, de caisse claire ni de charley ;
- pas de patch qui joue seul ;
- des objets expérimentaux dans l'esprit de la banque evoPlugin : matériaux frappés, frottés, secoués ;
- **toutes les modulations sont des fiches de la matrice**, visibles et modifiables (en général des fiches potard), et non plus des affectations cachées de la page EXPRESSION / MIDI (qui restent disponibles).

| N° | Famille | Principe |
|---|---|---|
| 001–008 | guides d'onde | le peigne en tube, fil, bûche, frappé par une courte rafale de l'enveloppe 3 (bruit, oscillateur, anneau) ; hauteur par la loi du peigne |
| 009–016 | métaux | FM par fiche potard (osc 1 → J), FM croisée, replieur refermé par l'enveloppe 2 |
| 017–024 | objets en anneau | deux anneaux de quatre oscillateurs suivis par KEY, dans le passe-haut |
| 025–032 | coques | filtre 2 qui oscille, levé à la frappe par le trapèze 3 (fiche potard), peau de bruit ; accordés au rendu |
| 033–040 | grains | aléatoire, bruit haché, peigne réaccordé à chaque grain |
| 041–048 | friction | tenus : la touche tient l'enveloppe, le bruit frotte un résonateur au bord de l'oscillation, l'aftertouch frotte plus fort ; s'éteint au relâchement |
| 049–056 | machines | balayages, sirène à limiteur de pente, solénoïde, basses à moteur |
| 057–064 | cartes et chaos | la touche déplace autre chose qu'une hauteur ; boucles de réinjection toujours derrière une enveloppe |

Expression, par des fiches, sur chaque patch :
- **molette (ligne 15)** : deux fiches de timbre (réaction du peigne, gain du replieur, fréquence du filtre ou du passe-haut, forme, couleur du bruit, vitesse de l'aléatoire) ; le générateur refuse un patch sans fiche de molette ;
- **vélocité (ligne 34)** : niveau de sortie et éclat de la frappe ;
- **aftertouch (ligne 16) : le corps qui respire.** Le corps du son (peigne, filtre, oscillateur ou replieur) passe aussi par une enveloppe libre (2 ou 3) en mode Key Held vers la sortie 2, dont le niveau est à 0 au repos. Une fiche potard AT → P (0,3) ouvre ce canal sous le doigt : à mi-pression il est au niveau 6 environ, à pleine pression 6 dB au-dessus. Il se ferme au relâchement. La frappe passe par la sortie 1, montée de deux divisions. Les patchs de friction ouvrent les deux sorties (AT → O, AT → P à 0,12) et poussent la résonance ;
- **bend** : la ligne KEY.

Avec `--render`, le générateur accorde les patchs à hauteur, vérifie silence, écrêtage et traînes, et égalise le volume (frappe seule, aftertouch à 0). Mesures sur les 64 patchs (`expr_check`, note C3 tenue 1,2 s) :
- l'aftertouch à fond monte le corps tenu de 10 à 40 dB au-dessus du repos ;
- la molette change le centroïde ou le niveau de façon audible sur presque tous ;
- au relâchement, le corps retombe à −40 / −60 dBFS en moins de 0,7 s, plus lentement sur les patchs de friction.

Valeurs de première passe, calibrées au rendu mais **non écoutées**.
