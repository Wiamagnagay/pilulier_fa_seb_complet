# Tutoriel – IA cardiaque : détecter la fibrillation auriculaire sur l'ESP32

Ce tutoriel va **de zéro jusqu'au modèle qui tourne sur l'ESP32 n°1** (Nœud cardiaque, ECG SparkFun AD8232). Retour à la page du projet : [Partie 2 – TinyML](TinyML-Pilulier-cardiaque).

> ✏️ Les zones « À compléter » sont à remplir avec VOS résultats.

## Sommaire
0. [Principe](#0-principe)
1. [Prérequis](#1-prérequis)
2. [Préparer les données PhysioNet](#2-préparer-les-données-physionet)
3. [Collecter vos propres ECG avec l'AD8232](#3-collecter-vos-propres-ecg-avec-lad8232)
4. [Créer le projet et importer les données](#4-créer-le-projet-et-importer-les-données)
5. [Créer l'impulse (fenêtre, traitement du signal, classifieur)](#5-créer-limpulse)
6. [Générer et regarder les caractéristiques](#6-générer-et-regarder-les-caractéristiques)
7. [Entraîner le réseau de neurones](#7-entraîner-le-réseau-de-neurones)
8. [Évaluer sur le jeu de test](#8-évaluer-sur-le-jeu-de-test)
9. [Optimisation : int8 ou float32](#9-optimisation--int8-ou-float32)
10. [Exporter et téléverser sur l'ESP32](#10-exporter-et-téléverser-sur-lesp32)
11. [Tester sur la carte](#11-tester-sur-la-carte)
12. [Améliorations possibles](#12-améliorations-possibles)

---

## 0. Principe

```
ECG (AD8232, 250 Hz) → détection des pics R → intervalle R-R de chaque battement
   → fenêtre des 20 derniers battements (rr, drr) → Flatten → réseau de neurones → normal / fa / bruit
```

- **rr** = temps entre deux battements, en millisecondes. **drr** = variation du rr d'un battement au suivant.
- Rythme normal : les rr varient peu et lentement, donc les drr restent petits.
- **FA** : les rr changent sans arrêt et sans motif, donc les drr sont grands, positifs puis négatifs.
- **Bruit** (mouvement, électrode mal collée) : on détecte de faux battements, ce qui donne des rr très courts ou très longs.

Le **même détecteur de pics R** sert pour les données d'entraînement (`outils/ecg_vers_edgeimpulse.py`) et sur l'ESP32 (`code/esp32_cardiaque/detecteur_r.h`). Sur un ECG réel, les deux versions trouvent exactement les mêmes battements. Le modèle voit donc des données calculées de la même façon pendant l'entraînement et sur la carte.

---

## 1. Prérequis

- Un compte gratuit sur https://studio.edgeimpulse.com
- Python 3 avec : `pip install wfdb numpy scipy`
- Arduino IDE avec le support ESP32 et la bibliothèque **PubSubClient**
- Pour collecter vos propres ECG : Node.js, puis `npm install -g edge-impulse-cli`

---

## 2. Préparer les données PhysioNet

1. Ouvrez https://physionet.org/content/challenge-2017/1.0.0/ et téléchargez **`training2017.zip`**. Dézippez-le : vous obtenez un dossier `training2017` avec des fichiers `.hea`, `.mat` et `REFERENCE.csv`.
2. Dans le dossier `outils` du dépôt, lancez :
   ```
   python ecg_vers_edgeimpulse.py --dossier chemin/vers/training2017 --sortie donnees_ecg
   ```
3. Ce que fait le script, pour chaque ECG :

| Étape | Détail | Pourquoi |
|---|---|---|
| Rééchantillonnage | 300 Hz → **250 Hz** | c'est la fréquence de l'AD8232 sur l'ESP32 |
| Détection des pics R | classe `DetecteurR`, identique au C++ de l'ESP32 | les mêmes calculs que sur la carte |
| Nettoyage | rr limités entre 200 et 2 500 ms ; ECG avec moins de 20 battements écartés | valeurs impossibles et ECG trop courts pour une fenêtre |
| Classes | N → `normal`, A → `fa`, ~ → `bruit` (les « autres rythmes » O sont écartés) | 3 classes, dont la normale |
| Équilibrage | au plus 1 500 ECG `normal` (option `--max-normal`) | sinon il y aurait environ 7 fois plus de normaux que de FA |
| Séparation | 80 % entraînement, 20 % test, au hasard par enregistrement (graine 42) | pour que le jeu de test ne contienne que des ECG jamais vus |
| Format | 1 fichier JSON par ECG au format d'acquisition Edge Impulse, nommé `classe.enregistrement.json` | Edge Impulse lit la classe dans le nom du fichier |
| Démo | `demo_ecg.h` : 3 ECG du **jeu de test** (2 FA, 1 normal), 30 s, en microvolts | pour montrer la FA en direct sans patient malade |

4. Regardez `donnees_ecg/resume.csv` :

| | normal | fa | bruit | Total |
|---|---|---|---|---|
| training | 1 138 | 549 | 151 | 1 838 |
| testing | 281 | 136 | 39 | 456 |

Soit 80 % / 20 % des 2 294 ECG gardés (les ECG de moins de 20 battements sont écartés).

---

## 3. Collecter vos propres ECG avec l'AD8232

Optionnel, mais **fortement conseillé** : ces enregistrements apprennent au modèle à quoi ressemble notre propre capteur.

1. Câblez l'AD8232 (voir la [page du projet](TinyML-Pilulier-cardiaque#4-matériel-et-câblage)). L'ordinateur doit être **un portable sur batterie**.
2. **Vérifier le signal** : dans `code/collecte_ecg/collecte_ecg.ino`, mettez `#define MODE 0`, téléversez, puis ouvrez **Outils → Traceur série** (115200 bauds). Vous devez voir un ECG avec des pics nets. Si le signal est plat ou bruité, vérifiez les électrodes, rapprochez-les du cœur et restez immobile.
3. **Collecter** : passez à `#define MODE 1` et téléversez. La carte envoie une ligne `rr,drr` par battement. Fermez le moniteur série, puis lancez :
   ```
   edge-impulse-data-forwarder --frequency 1
   ```
   Choisissez le projet `ecg_fa_seb` (créé à l'étape 4) et nommez les axes **`rr,drr`**. Il y a une valeur par battement, environ une par seconde : la fréquence de 1 Hz est « nominale ».
4. Dans **Data acquisition → Record new data** : longueur d'échantillon **60 000 ms**.

| Classe | Ce qu'on fait | Quantité conseillée |
|---|---|---|
| `normal` | assis, calme, électrodes bien collées | 5 min par personne, 3 personnes |
| `bruit` | bouger les bras, tirer doucement sur les câbles, électrode à moitié décollée | 3 min au total |

> ✏️ À compléter : qui a enregistré, combien de minutes par classe.

---

## 4. Créer le projet et importer les données

1. Edge Impulse Studio → **Create new project** → nom : **`ecg_fa_seb`**. Ce nom donne le nom de la bibliothèque Arduino, `ecg_fa_seb_inferencing.h`, utilisé dans le code.
2. **Data acquisition → Add data → Upload data** :
   - sélectionnez tous les fichiers de `donnees_ecg/training`, catégorie **Training**, label **Infer from filename** → Upload ;
   - recommencez avec `donnees_ecg/testing`, catégorie **Testing**.
3. Vérifiez la répartition (environ 80/20) et ouvrez quelques échantillons. Un échantillon `fa` doit montrer un `rr` en dents de scie, un échantillon `normal` une courbe presque plate.

---

## 5. Créer l'impulse

**Impulse design → Create impulse** :

| Bloc | Paramètre | Valeur | Explication |
|---|---|---|---|
| Time series data | Window size | **20 000 ms** | 20 valeurs à 1 Hz « nominal », soit **20 battements** |
| | Window increase (stride) | **2 000 ms** | une nouvelle fenêtre tous les 2 battements, comme sur l'ESP32 |
| | Frequency | **1 Hz** | une valeur par battement |
| | Zero-pad data | **décoché** | tous les ECG ont au moins 20 battements |
| Processing block | **Flatten** | axes `rr`, `drr` | résume chaque fenêtre par des statistiques |
| Learning block | **Classification** | | |

Cliquez sur **Save Impulse**, puis ouvrez **Flatten** :

| Paramètre | Valeur |
|---|---|
| Scale axes | **0.001** (les ms deviennent des secondes, ce qui donne des valeurs proches de 1, plus faciles à apprendre) |
| Average, Minimum, Maximum, Root-mean square, Standard deviation, Skewness, Kurtosis | **tous cochés** |

Cela donne 7 caractéristiques × 2 axes = **14 caractéristiques** par fenêtre. Cliquez sur **Save parameters**.

---

## 6. Générer et regarder les caractéristiques

**Flatten → Generate features**, puis regardez le **Feature explorer**. Mettez par exemple l'écart-type de `drr` sur un axe et la moyenne de `rr` sur l'autre.

Ce qu'on s'attend à voir :
- `normal` : écart-type de drr **faible**, groupe compact ;
- `fa` : écart-type et RMS de drr **élevés** ;
- `bruit` : minimum et maximum extrêmes (faux battements). Ce groupe chevauche en partie `fa`.

![Feature explorer](https://raw.githubusercontent.com/Wiamagnagay/pilulier_fa_seb_complet/main/wiki/images/ia_coeur_features.png)

Les ECG `normal` forment un groupe serré (rythme régulier), les ECG `fa` sont étalés avec des `rr` plus courts et irréguliers, et les ECG `bruit` sont dispersés et chevauchent en partie la FA.

---

## 7. Entraîner le réseau de neurones

**Classifier** :

| Paramètre | Valeur |
|---|---|
| Number of training cycles (époques) | **100** |
| Learning rate | **0,0005** |
| Batch size (Advanced training settings) | 32 |
| Validation set size | 20 % |
| Auto-weight classes | **coché** (les classes `fa` et `bruit` sont plus petites) |
| Architecture | Input (14) → **Dense 20 neurones** → **Dense 10 neurones** → sortie (3 classes) |

Cliquez sur **Start training**. Regardez la précision de validation, la matrice de confusion de validation et l'explorateur des données (points mal classés).

![Entraînement](https://raw.githubusercontent.com/Wiamagnagay/pilulier_fa_seb_complet/main/wiki/images/ia_coeur_entrainement.png)

Précision de validation (int8) = **88,8 %**, perte = **0,37**, AUC = 0,97. F1 : `normal` 0,94, `fa` 0,90, `bruit` 0,59.

---

## 8. Évaluer sur le jeu de test

**Model testing → Classify all**.

![Test](https://raw.githubusercontent.com/Wiamagnagay/pilulier_fa_seb_complet/main/wiki/images/ia_coeur_test.png)

Précision sur le jeu de test (float32) = **86,79 %**, AUC = 0,97. 84,9 % des fenêtres de FA sont reconnues, seulement 2,9 % sont prises pour un rythme normal, et 1,7 % des fenêtres normales sont classées FA. ✏️ Relancer **Classify all** avec la version **Quantized (int8)** pour avoir le chiffre de la version déployée.

**Analyse des erreurs** (à adapter à votre matrice) :
- **`fa` ↔ `bruit`** : dans les deux cas, les intervalles R-R sont irréguliers. Le bruit crée de faux battements, ce qui produit des rr très courts suivis de rr longs.
- **`normal` → `fa`** : un rythme sinusal avec beaucoup d'extrasystoles (battements prématurés) devient lui aussi irrégulier.
- **`fa` → `normal`** : une FA avec une fréquence très régulière (rare), ou une fenêtre à cheval entre une FA et un rythme normal.

**Améliorations essayées** : ✏️ À compléter (fenêtre de 30 battements, plus d'époques, ajout de vos propres ECG, réglage de `--max-normal`, etc.).

---

## 9. Optimisation : int8 ou float32

**Deployment** : choisissez la cible **Espressif ESP-EYE (ESP32 240MHz)** en haut à droite, cochez **Enable EON Compiler**, puis comparez les deux versions :

![int8](https://raw.githubusercontent.com/Wiamagnagay/pilulier_fa_seb_complet/main/wiki/images/ia_coeur_int8.png)

| Version | Précision | Temps d'inférence estimé | RAM | Flash |
|---|---|---|---|---|
| Quantized (int8) | ✏️ | 1 ms | 1,3 Ko | 14,1 Ko |
| Unoptimized (float32) | 86,79 % (test) | ✏️ | ✏️ | ✏️ |

**Choix : int8.** Le modèle est très petit (14 entrées, 2 couches), donc la différence de précision doit être faible, et l'int8 prend moins de mémoire.

---

## 10. Exporter et téléverser sur l'ESP32

1. **Deployment → Arduino library** → **Build**. Le fichier `ecg_fa_seb_inferencing.zip` est téléchargé.
2. Arduino IDE → **Croquis → Inclure une bibliothèque → Ajouter la bibliothèque .ZIP**.
3. Copiez `donnees_ecg/demo_ecg.h` dans `code/esp32_cardiaque/` : il remplace le fichier vide.
4. Ouvrez `esp32_cardiaque.ino`, puis remplissez `ssid`, `password` et `mqtt_server`. Téléversez. La première compilation est longue.

**Rôle de chaque partie du code** :

| Partie | Rôle |
|---|---|
| `tacheECG` (cœur 1, priorité 3) | lit l'AD8232 toutes les 4 ms, vérifie les électrodes (LO+/LO-, avec un anti-rebond de 0,2 s), passe chaque échantillon au détecteur. À chaque battement : rr, drr, pouls, et toutes les 2 battements, la fenêtre des 20 derniers part vers l'IA |
| `detecteur_r.h` | détection des pics R : ligne de base retirée, dérivée, carré, moyenne sur 0,12 s, seuil adaptatif (35 % du niveau récent), période réfractaire de 0,25 s |
| `tacheIA` (cœur 1, priorité 1) | `run_classifier()` sur la fenêtre, classe la plus probable, ligne `[IA]` dans le moniteur série |
| `tacheMQTT` (cœur 0) | publie le résultat, l'état (pouls, électrodes) et la trace ECG ; reçoit les commandes de démo |
| Mode démo | `seb/coeur/demo` = `fa` / `normal` / `stop` : la tâche ECG lit l'ECG de `demo_ecg.h` au lieu de l'AD8232, à la même vitesse (250 Hz). Le détecteur et l'IA restent les mêmes |

---

## 11. Tester sur la carte

**Si le moniteur série affiche `[ECG] Electrode decollee : analyse en pause (LO+=…, LO-=…)`** : l'AD8232 signale qu'une électrode ne touche pas la peau, et l'analyse attend. Téléversez `code/test_ad8232/test_ad8232.ino`, qui affiche LO+, LO- et la valeur ECG 4 fois par seconde, puis vérifiez :

| Ce que vous voyez | Cause probable | Que faire |
|---|---|---|
| LO+ = 1 ou LO- = 1, stable | une électrode ne touche pas bien la peau | électrode neuve (gel humide), peau propre et sèche, câble bien clipsé |
| LO+ et LO- = 1 | personne ne porte les électrodes, ou fil vert (RL) décollé | coller les 3 électrodes |
| des 0 et des 1 qui changent sans arrêt, sans bouger | fil LO+ ou LO- mal branché (GPIO34/35 n'ont pas de résistance interne) | refaire le câblage LO+ → IO34, LO- → IO35 |
| LO+ = 0, LO- = 0 mais ECG toujours à 0 ou 4095 | fil OUTPUT ou alimentation | OUTPUT → IO36, 3.3V → 3V3, GND → GND |

Quand le test affiche `electrodes OK` et un ECG qui bouge, revenez à `esp32_cardiaque.ino`. Après `[ECG] Electrodes OK`, il faut **20 battements** (environ 20 s) avant la première ligne `[IA]`. Restez immobile pendant ce temps.


Moniteur série (115200 bauds), exemple de format :
```
[IA] normal (confiance 0.97) | inference 0.85 ms | 74 bpm | capteur | bruit 0.01 fa 0.02 normal 0.97
```

> ✏️ À compléter : capture → `images/ia_coeur_serial.png`

| Essai | Fois | Bien classé sur la carte | Résultat Edge Impulse (test) |
|---|---|---|---|
| Personne au repos (`normal`) | 10 fenêtres | | |
| Personne qui bouge (`bruit`) | 10 fenêtres | | |
| Démo « FA réelle » (`fa`) | 2 ECG | | |
| Démo « ECG normal » | 1 ECG | | |
| Personne hors du groupe, au repos | 10 fenêtres | | |

---

## 12. Améliorations possibles

- Ajouter la classe `autre` (autres rythmes du Challenge 2017) avec `--avec-autre`, pour réduire les fausses FA.
- Utiliser des fenêtres plus longues (30 ou 40 battements), plus fiables mais plus lentes à réagir.
- Lancer l'**EON Tuner** d'Edge Impulse pour chercher automatiquement une meilleure architecture.
- Ajouter un 3e axe de qualité du signal (par exemple l'amplitude des pics R).
