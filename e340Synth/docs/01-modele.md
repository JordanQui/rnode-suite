# Modèle du Cloud Generator et extensions RNODE

## Ce que décrit le constructeur

Le module calcule simultanément huit rampes et huit sinus. Spread détache les fréquences de leur centre selon une progression exponentielle. Chaos ajoute une modulation aléatoire individuelle. Chaos BW en modifie la vitesse en six positions. Le commutateur de densité engage deux, quatre ou huit oscillateurs et compense leur somme. Les deux sorties du matériel sont nominalement de 10 V crête à crête. [Fiche constructeur](https://synthtech.com/eurorack/E340/) · [Manuel, p. 2](https://synthtech.com/docs/E340_manual.pdf)

Le guide de montage identifie le potentiomètre de calibration V/oct, la carte DSP et le câblage des entrées. Le manuel indique un seuil de synchronisation de +0,25 V et la fiche commerciale +0,6 V. Le moteur retient +0,25 V et interpole le franchissement à l'intérieur de l'échantillon. Les deux formes repartent du bas de leur cycle. [Guide du kit](https://synthtech.com/docs/E340_diy.pdf) · [Manuel](https://synthtech.com/docs/E340_manual.pdf) · [Fiche technique](https://synthtech.com/eurorack/E340/)

## Hypothèses implémentées

| Élément | Implémentation et portée |
| --- | --- |
| Distribution | Avec la loi E340, le rapport à la fondamentale vaut 1 + a × S. Les huit coefficients a sont 0, 1, −0,93, 0,66, −0,71, 0,36, −0,42 et 0,13. S vaut expm1(6,9 × position) / expm1(6,9). Les coefficients sont des choix de modélisation. |
| Phases et densité | Accumulateurs de phase 32 bits, lecture conjointe du sinus et de la rampe, compensation 1/N. Le déphasage produit naturellement battements, renforcements et annulations. |
| Chaos | Huit bruits pseudo-aléatoires indépendants traversent un passe-bande. Les coupures hautes sont réparties logarithmiquement entre 0,7 et 700 Hz. La coupure basse vaut 1/32 de la haute. La normalisation maintient la dispersion RMS approximativement constante quand BW change. La profondeur suit 1,25 × S × fréquence centrale. Ces fréquences et cette profondeur sont estimées. |
| Commandes | Les notes MIDI et l'accordage pilotent la hauteur. La matrice additionne les modulations de Spread, Chaos et BW à la position du bouton avant limitation. Le second oscillateur alimente FM et Sync à fréquence audio. Les CV sont représentées à l'intérieur du synthétiseur. Le plug-in expose un bus audio de sortie. |
| Conversion et sortie | La reconstruction utilise un Bessel d'ordre trois autour de 10 kHz avec une tolérance par voix. Le modèle direct travaille en virgule flottante. Résolution du convertisseur, horloge d'origine et valeurs de composants restent indéterminées. Decimate est un traitement créatif sur le chemin MIX. |

Le Bessel reprend une topologie documentée sur l'E350 apparenté. Seule la bande de sortie annoncée pour l'E340 fournit ici une contrainte de calibration. Les documents consultés donnent le câblage et les comportements, sans publier les tables du firmware. VCV indique que son édition commerciale utilise le firmware d'origine. Le banc de cette réalisation utilise les spécifications publiques. [Schéma fonctionnel E350](https://synthtech.com/docs/E350_manual.pdf) · [Édition VCV](https://vcvrack.com/SynthesisTechnology)

## Chaîne expérimentale

Dans MIX, le nuage passe par la reconstruction, puis par les transformations spectrales actives, les étages couplés et le low-pass gate. Un générateur d'impact excite le corps résonant à huit modes. La boucle renvoie une portion filtrée et limitée de cette sortie vers la phase du nuage. Son retard d'un échantillon interne et sa limitation maintiennent le calcul causal. Le second oscillateur permet aussi la FM linéaire et exponentielle, la modulation de phase et la modulation en anneau.

La source Ring intègre un système de Lorenz-96 à huit variables couplées. Force en change le régime. Swarm ajoute une composante commune. Lock agit sur l'ordre des phases. Orbit fournit deux coordonnées de Lorenz-63 à la matrice. Ces commandes appartiennent à l'instrument RNODE.

## Intégration dans la suite

Les instruments du dossier parent partagent la séparation processeur JUCE, éditeur et moteur DSP. Le E340 utilise les sections, boutons, sélecteurs, affichage de valeur et gestion de presets de la famille RnodeUi. Le panneau isole les commandes historiques en haut à gauche. Les banques, la matrice bipolaire, le MPE et les accordages suivent les conventions de la suite.

Dans MIX, les saturations asymétriques et la charge du condensateur de liaison reprennent les modèles de ppgSynth, granuSynth et evoPlugin. Les tolérances restent fixes pour chaque voix. La dérive lente affecte la commande de hauteur commune. Après sommation, le modèle de kickSynth/LineAmp reproduit l'évolution du point de polarisation d'un étage de classe A. Deux notes fortes peuvent ainsi interagir même quand elles sont portées par des voix distinctes. Ces circuits donnent la couleur Airnode à l'instrument.

Les phases sont traitées par groupes SIMD de quatre. La rampe reçoit une correction polynomiale et le folder utilise une primitive pour réduire le repliement spectral. Les voies gauche et droite de l'amplificateur sont calculées ensemble. Le facteur de qualité 1×, 2× ou 4× s'applique à l'ensemble du moteur dans cette version. Les blocs de synthèse inactifs et les voix au repos évitent le travail correspondant.
