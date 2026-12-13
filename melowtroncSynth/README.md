# Melowtronc (RNODE MLT-400)

Le Mellotron 400 dans la suite RNODE : 35 touches, 35 bandes de 8 secondes à trois pistes, un cabestan commun, un bloc de têtes qui glisse d'une piste à l'autre, et l'électronique d'origine modélisée d'après ses schémas. VST3, AU et application autonome (macOS).

Melowtronc n'est ni affilié aux ayants droit du nom Mellotron, ni approuvé par eux. Le modèle suit les documents de la machine et n'a pas été comparé à un appareil réel.

## Les bandes

**Aucun son de Mellotron n'est inclus.** Les douze bandes ont été fabriquées pour ce plug-in (`tools/make_tapes.py`), note par note, à partir de banques du domaine public (CC0). Ce sont donc d'autres musiciens que ceux des bandes d'origine, joués par le même genre de machine.

| Bande | Source |
|---|---|
| 3 Violins, String Section, Cello | violon solo, sections de violons, altos et violoncelles. Sous le Sol3, les « 3 Violins » sont des altos et des violoncelles |
| Flute | flûte, et flûte à bec basse sous le La3 |
| 8 Voice Choir | **synthétisé** (4 hommes, 4 femmes, formants de « ah ») : je n'ai pas trouvé de chœur CC0 |
| Brass, French Horn, Tenor Sax, Clarinet, Oboe | trompettes, trombones et cors ; cors ; sax ; clarinette ; hautbois (basson sous le Sol#3) |
| Church Organ, Vibraphone | orgue à tuyaux, vibraphone |

Les échantillons viennent de VSCO 2 Community Edition et de VCSL, de Versilian Studios (Sam Gossner).

**User Folder** : chaque piste accepte un dossier de fichiers audio. Un fichier qui porte sa note dans son nom (`Flute_A#3.wav`, `choir 60.aif`, C4 = 60) va sur sa touche, et les touches manquantes prennent le plus proche. Sans note dans les noms : un fichier par touche, dans l'ordre alphabétique. Un fichier seul est joué à partir de C4. Le chemin du dossier est gardé dans le projet et dans les presets.

## Jouer

- **Tape Frame** : une bande par piste. Le bloc de têtes se glisse à la souris : A, A+B, B, B+C, C (Maj = n'importe où). Entre deux pistes, il lit un peu des deux, moins fort.
- **Control Panel** : Volume, Tone et Pitch (±15 %), comme sur la machine. Tone est la seconde moitié de l'égaliseur de bande : à 3 environ la réponse est à peu près plate, à 10 elle est brillante et nue.
- **Motor** : CMC-10 (le premier asservissement : il pompe et s'essouffle à partir de 6 ou 7 touches) ou SMS-2 (plus ferme). Pleurage, scintillement, demi-vitesse et double vitesse.
- **Tapes** : départ, fin à 8 s ou boucle, lecture à l'envers. Avec **Spring**, la bande met jusqu'à 0,7 s à revenir, et une touche rejouée trop tôt repart d'où elle en est.
- **Keys** : attaque et relâchement du patin, vélocité vers le niveau ou vers l'appui (la machine n'en a pas : 0 par défaut), **Wear** pour l'écart entre les 35 touches.
- **Tape > Heads > Amplifiers** : **Rec Level** sature la bande, les aigus d'abord. **Head Gain** pousse le préampli, sans changer beaucoup le volume.
- **Expression** : aftertouch (canal, polyphonique ou MPE), molette, slide CC74, souffle CC2 et pédale CC4, chacun vers **VCA**, Pad, Pitch, Head Pos, Tone, Wow, Flutter ou Head Gain. VCA à profondeur positive : la pression ouvre la note ; négative : elle la ferme. CC11 est toujours la pédale d'expression, CC64 le sustain. Un souffle ou une pédale qui n'a encore rien envoyé ne ferme rien.
- **MPE** (par défaut) : sur les canaux 2 à 16, chaque note a son bend (**MPE Bend**, ±48), sa pression, son slide et sa molette ; le canal 1 reste un clavier ordinaire (**Bend**, ±2). Tone et Head Gain agissent sur des circuits communs : ils suivent le doigt qui demande le plus. Une note relâchée garde son expression. **STD** : tous les canaux sont un clavier ordinaire. Les presets ne changent ni le mode ni MPE Bend.
- **Ableton Live** : un plug-in hors mode MPE reçoit tout sur le canal 1, sans bend ni slide par note. Melowtronc se déclare MPE, ce que Live lit en AU. En VST3, activer « Enable MPE Mode » dans le menu contextuel du plug-in.
- **Spread** : les touches réparties de gauche à droite, à travers deux jeux d'amplificateurs. À 0, la machine est mono.
- Distortion de l'Evolver, microtuning (Scala, MTS-ESP) et suréchantillonnage comme dans le reste de la suite. Pas de réverbération ni de delay.

39 sons d'usine. Les « M400 » gardent les 35 touches et les 8 secondes, les « Touch » sont faits pour la pression et le slide, d'autres font ce que la machine ne pouvait pas faire.

## La chaleur

Il n'y a pas de bouton « Analog » : les circuits sont toujours là. La couleur vient de la courbe de la bande, des pertes de contact sous le patin, du préampli et de l'ampli de ligne, qui écrêtent chacun de façon asymétrique, et du moteur. Voir `docs/01-machine.md` (sources, modèles, hypothèses) et `docs/02-validation.md` (comparaison à ngspice, tests).

## Construire

```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build -j8
build/mlt_validate spice/ref                                        # amplificateurs contre ngspice
build/mlt_selftest_artefacts/Release/mlt_selftest                   # plug-in sans hôte
build/mlt_render_artefacts/Release/mlt_render bank                  # niveaux de la banque
build/mlt_render_artefacts/Release/mlt_render cpu
build/mlt_render_artefacts/Release/mlt_render wav <dossier>         # une phrase par son
python3 spice/run_refs.py <dossier temporaire>                      # refait spice/ref (long)
python3 tools/make_tapes.py <dossier des échantillons> [bande ...]  # refait les bandes
python3 tools/check_tapes.py                                        # longueur, justesse, trous
```

Les bandes (32 Mo environ) voyagent dans les bundles, sous `Contents/Resources/Tapes`. En mémoire, une bande prend 18 Mo, partagés entre les instances.
