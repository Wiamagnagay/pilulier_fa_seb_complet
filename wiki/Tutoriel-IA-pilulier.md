# Tutoriel – IA du pilulier : reconnaître les gestes avec le SEN-MPU6050

Ce tutoriel va **de zéro jusqu'au modèle qui tourne sur l'ESP32 n°2** (Nœud pilulier). Retour à la page du projet : [Partie 2 – TinyML](TinyML-Pilulier-cardiaque).

> ✏️ Les zones « À compléter » sont à remplir avec VOS résultats.

## Sommaire
0. [Principe](#0-principe)
1. [Prérequis et montage](#1-prérequis-et-montage)
2. [Créer le projet et brancher le data forwarder](#2-créer-le-projet-et-brancher-le-data-forwarder)
3. [Collecter les gestes](#3-collecter-les-gestes)
4. [Nettoyer, découper et répartir les données](#4-nettoyer-découper-et-répartir-les-données)
5. [Créer l'impulse](#5-créer-limpulse)
6. [Traitement du signal : Spectral Analysis](#6-traitement-du-signal--spectral-analysis)
7. [Entraîner le classifieur et la détection d'anomalie](#7-entraîner-le-classifieur-et-la-détection-danomalie)
8. [Évaluer sur le jeu de test](#8-évaluer-sur-le-jeu-de-test)
9. [Optimisation : int8 ou float32](#9-optimisation--int8-ou-float32)
10. [Exporter et téléverser sur l'ESP32](#10-exporter-et-téléverser-sur-lesp32)
11. [Tester sur la carte](#11-tester-sur-la-carte)
12. [Jeux de données open source proches](#12-jeux-de-données-open-source-proches)

---

## 0. Principe

```
SEN-MPU6050 (6 axes, 50 Hz) → fenêtre de 2 s glissante (toutes les 0,5 s)
   → Spectral Analysis → réseau de neurones → repos / prise / transport / chute
                        → K-means → score d'anomalie (geste jamais vu)
```

| Classe | Geste | Rôle dans le scénario |
|---|---|---|
| `repos` | pilulier posé sur la table (petits chocs de la table compris) | situation **normale** |
| `prise` | soulever, ouvrir un compartiment, pencher pour verser dans la main, refermer | confirme la prise recommandée |
| `transport` | pilulier tenu en marchant, mis dans un sac ou une poche | non critique |
| `chute` | le pilulier tombe de la table ou de la main | **critique** : médicaments renversés |

---

## 1. Prérequis et montage

- Compte Edge Impulse, Node.js, puis `npm install -g edge-impulse-cli`
- Câblage : VCC → 3V3, GND → GND, SDA → IO21, SCL → IO22 (voir la [page du projet](TinyML-Pilulier-cardiaque#4-matériel-et-câblage))
- Le module est **collé au fond du pilulier**, toujours dans le même sens, avec des fils souples de 50 cm à 1 m
- Des bonbons dans les compartiments, et un coussin ou un tapis pour les chutes

Réglages du capteur, identiques dans le sketch de collecte et dans le sketch final :

| Réglage | Valeur | Pourquoi |
|---|---|---|
| Accéléromètre | ±8 g, en m/s² | une chute dépasse souvent 2 g |
| Gyroscope | ±500 °/s | rotations rapides quand on verse les pilules |
| Filtre passe-bas interne | environ 21 Hz | évite le repliement de spectre à 50 Hz |
| Fréquence | 50 Hz | suffisante pour des gestes de la main |

---

## 2. Créer le projet et brancher le data forwarder

1. Edge Impulse Studio → **Create new project** → nom : **`pilulier_seb`**. La bibliothèque s'appellera `pilulier_seb_inferencing.h`.
2. Téléversez `code/collecte_pilulier/collecte_pilulier.ino` (`MODE_CSV 0`) sur l'ESP32 n°2, puis **fermez le moniteur série**.
3. Lancez :
   ```
   edge-impulse-data-forwarder --frequency 50
   ```
   Connectez-vous, choisissez `pilulier_seb`, et nommez les axes **`accX,accY,accZ,gyrX,gyrY,gyrZ`**.
4. Dans **Data acquisition**, l'ESP32 apparaît comme appareil connecté.

**Sans data forwarder** (par exemple si `npm install -g edge-impulse-cli` échoue sous Windows avec une erreur `node-gyp` / `Visual Studio`) : utilisez le script Python `outils/enregistrer_gestes.py`. Gardez `collecte_pilulier.ino` en `MODE_CSV 0` et fermez le moniteur série, puis :

```
pip install pyserial
python enregistrer_gestes.py --liste
python enregistrer_gestes.py --port COM5 --label prise --nombre 40
```

Sans droits administrateur, `pip install --user pyserial` suffit ; ou bien copiez le dossier `serial` de pyserial (licence BSD) à côté du script, et il n'y a rien à installer.

Le script enregistre 10 s à chaque appui sur Entrée (`s` supprime le dernier enregistrement, `q` arrête ; `--continu` enchaîne sans appuyer). Il écrit un fichier `label.date_numéro.json` par enregistrement dans `gestes_pilulier/`. Dans Edge Impulse : **Data acquisition → Add data → Upload data → Select a folder**, catégorie **Automatically split between training and testing**, label **Infer from filename**. Les étapes 3 et 4 restent les mêmes (sauf « Perform train / test split », déjà fait à l'import).

---

## 3. Collecter les gestes

**Data acquisition → Record new data** : choisissez le label et une **longueur de 10 000 ms**.

| Classe | Protocole | Quantité conseillée |
|---|---|---|
| `repos` | pilulier posé ; parfois taper sur la table, poser une tasse à côté, faire glisser un peu la boîte | 5 min au total |
| `prise` | à chaque enregistrement : prendre le pilulier, ouvrir un compartiment (changer de compartiment), verser un bonbon dans la main, refermer, reposer. 1 ou 2 gestes par enregistrement | environ 60 gestes |
| `transport` | marcher en tenant le pilulier, le mettre dans une poche ou un sac, monter un escalier | 5 min au total |
| `chute` | lâcher le pilulier depuis la table ou la main sur un coussin (avant, côté, à l'envers) | environ 40 chutes |

- **Personnes** : les 3 membres du groupe, chacun avec sa façon de faire. ✏️ À compléter : qui a fait quoi.
- **Notre collecte** : avec le script `enregistrer_gestes.py`, **21 min 1 s** de données d'entraînement, soit 4 457 fenêtres.

![Enregistrement des chutes](https://raw.githubusercontent.com/Wiamagnagay/pilulier_fa_seb_complet/main/wiki/images/collecte_pilulier_script.png)
- **Bonus « personne inconnue »** : une personne hors du groupe fait 10 prises et 5 chutes, enregistrées **directement dans la catégorie Testing** (jamais vues à l'entraînement).

---

## 4. Nettoyer, découper et répartir les données

1. **Supprimer** les enregistrements ratés (fil arraché, mauvais label).
2. **`chute`** : chaque enregistrement de 10 s contient une seule chute. Utilisez **⋮ → Split sample**, avec une longueur de **2 000 ms**, pour ne garder que l'impact. Sinon, les secondes immobiles avant la chute seraient étiquetées `chute`.
3. **`prise`** : utilisez **⋮ → Crop sample** pour enlever les secondes sans geste au début et à la fin.
4. **Répartition** : **Dashboard → Perform train / test split**, environ **80 / 20**.

> ✏️ À compléter :

| Classe | Entraînement | Test |
|---|---|---|
| repos | | |
| prise | | |
| transport | | |
| chute | | |

---

## 5. Créer l'impulse

| Bloc | Paramètre | Valeur | Explication |
|---|---|---|---|
| Time series data | Window size | **2 000 ms** | un geste de chute ou de prise tient en 2 s |
| | Window increase (stride) | **200 ms** | beaucoup de fenêtres à partir de chaque enregistrement |
| | Frequency | **50 Hz** | |
| | Zero-pad data | **coché** | les échantillons de chute découpés à 2 s |
| Processing block | **Spectral Analysis** | 6 axes | |
| Learning block | **Classification** | | |
| Learning block | **Anomaly Detection (K-means)** | | bonus : gestes jamais vus |

---

## 6. Traitement du signal : Spectral Analysis

| Paramètre | Valeur |
|---|---|
| Scale axes | 1 |
| Input decimation ratio | 1 |
| Filter type / Cut-off frequency / Order | **low** / **10 Hz** / **6** |
| Type | **FFT** |
| FFT length | **64** |
| Take log of spectrum | **oui** |
| Overlap FFT frames | **oui** |

Vous pouvez aussi cliquer sur **Autotune parameters**. Dans ce cas, notez les valeurs choisies dans le wiki. Ensuite : **Save parameters → Generate features**.

Le bloc calcule, pour chaque axe, des statistiques (RMS, asymétrie, aplatissement…) et l'énergie par bande de fréquence.

**Feature explorer, ce qu'on s'attend à voir** :
- `repos` : tout près de zéro (pas de mouvement) ;
- `chute` : RMS très élevé (impact) ;
- `transport` : énergie autour de 2 Hz (rythme de la marche) ;
- `prise` : rotations (gyroscope) plus fortes que pour le transport.

![Feature explorer](https://raw.githubusercontent.com/Wiamagnagay/pilulier_fa_seb_complet/main/wiki/images/ia_pilulier_features.png)

Comme prévu : `repos` est isolé, `chute` est à part (impact), `prise` et `transport` se chevauchent en partie. Traitement du signal sur la carte (estimation) : 50 ms, 3 Ko de RAM.

---

## 7. Entraîner le classifieur et la détection d'anomalie

**Classifier** :

| Paramètre | Valeur |
|---|---|
| Number of training cycles | **60** |
| Learning rate | **0,0005** |
| Batch size | 32 |
| Validation set size | 20 % |
| Auto-weight classes | **coché** |
| Architecture | Input → **Dense 20** → **Dense 10** → 4 classes |

**Anomaly detection** :

| Paramètre | Valeur |
|---|---|
| Cluster count | **32** |
| Axes | **Select suggested axes** (les RMS) |
| Seuil d'anomalie | 0,3 (au-dessus, le dashboard affiche « geste inhabituel ») |

![Entraînement](https://raw.githubusercontent.com/Wiamagnagay/pilulier_fa_seb_complet/main/wiki/images/ia_pilulier_entrainement.png)

![Validation](https://raw.githubusercontent.com/Wiamagnagay/pilulier_fa_seb_complet/main/wiki/images/ia_pilulier_validation.png)

![Anomalies](https://raw.githubusercontent.com/Wiamagnagay/pilulier_fa_seb_complet/main/wiki/images/ia_pilulier_anomalie.png)

Précision de validation (float32) = **97,2 %**, perte = **0,08**, AUC = 1,00. Le réseau reçoit **108 caractéristiques**.

---

## 8. Évaluer sur le jeu de test

**Model testing → Classify all**.

![Test](https://raw.githubusercontent.com/Wiamagnagay/pilulier_fa_seb_complet/main/wiki/images/ia_pilulier_test.png)

![Matrice de confusion](https://raw.githubusercontent.com/Wiamagnagay/pilulier_fa_seb_complet/main/wiki/images/ia_pilulier_confusion.png)

Précision sur le jeu de test (float32) = **94,00 %**, AUC = 0,98. `repos` : 100 % ; `transport` : 93,9 % ; `chute` : 90,9 % (une chute signalée comme anomalie, score 0,41) ; `prise` : 88,4 % (9,5 % prises pour du transport).

**Confusions attendues** (à adapter) :
- **`prise` ↔ `transport`** : dans les deux cas, on soulève la boîte et on la déplace ; seules les rotations diffèrent.
- **`prise` ↔ `repos`** : une prise très douce bouge très peu le pilulier.
- **`chute` ↔ `prise`** : une prise brusque, quand on pose le pilulier fort sur la table, ressemble à un petit impact.

**Améliorations essayées** : ✏️ À compléter.

---

## 9. Optimisation : int8 ou float32

**Deployment**, cible **Espressif ESP-EYE (ESP32 240MHz)**, **EON Compiler** activé :

![float32](https://raw.githubusercontent.com/Wiamagnagay/pilulier_fa_seb_complet/main/wiki/images/ia_pilulier_float32.png)

![int8](https://raw.githubusercontent.com/Wiamagnagay/pilulier_fa_seb_complet/main/wiki/images/ia_pilulier_int8.png)

| Version | Précision | Temps d'inférence (estimé) | RAM | Flash du réseau |
|---|---|---|---|---|
| Quantized (int8) | 93,22 % | 51 ms (50 + 1) | 3,2 Ko | 16,4 Ko |
| Unoptimized (float32) | 94,00 % | 52 ms (50 + 2) | 3,2 Ko | 20,1 Ko |

**Choix : int8** (18 % de flash en moins pour moins d'un point de précision perdu). Pour avoir la version int8, il faut cocher **Profile int8 model** dans les réglages avancés du classifieur avant l'entraînement.

---

## 10. Exporter et téléverser sur l'ESP32

1. **Deployment → Arduino library → Build** : le fichier `pilulier_seb_inferencing.zip` est téléchargé.
2. Arduino IDE → **Croquis → Inclure une bibliothèque → Ajouter la bibliothèque .ZIP**.
3. Ouvrez `code/esp32_pilulier/esp32_pilulier.ino`, remplissez le WiFi et l'IP de la Raspberry, puis téléversez.

| Partie du code | Rôle |
|---|---|
| `mpuDemarrer()` / `mpuLire()` | règle le capteur et lit les 6 axes, **exactement comme la collecte** |
| `tacheMPU` (priorité 3) | 1 échantillon toutes les 20 ms dans un **tampon circulaire** de 2 s ; elle interrompt l'inférence pour garder 50 Hz |
| `tacheIA` (priorité 1) | toutes les 0,5 s : copie la fenêtre dans l'ordre, appelle `run_classifier()`, écrit la ligne `[IA]` |
| `tacheMQTT` (cœur 0) | publie `seb/pilulier/resultat` |
| `mutexTampon` | empêche de lire le tampon pendant qu'il est écrit |

---

## 11. Tester sur la carte

Moniteur série sur notre carte :

![Inférence sur l'ESP32](https://raw.githubusercontent.com/Wiamagnagay/pilulier_fa_seb_complet/main/wiki/images/ia_pilulier_serial.png)

Temps mesuré : **14,8 ms** par analyse (traitement du signal 13 ms + réseau 1 ms).

| Essai | Fois | Bien classé sur la carte | Edge Impulse (test) |
|---|---|---|---|
| prise | 10 | | |
| chute (coussin) | 10 | | |
| transport | 10 | | |
| repos | 10 | | |
| personne hors du groupe : prise | 10 | | |

---

## 12. Jeux de données open source proches

Il n'existe **pas** de jeu de données public avec un capteur placé **dans un pilulier**. C'est pourquoi la collecte du groupe est la source principale (et la seule qui correspond exactement à notre capteur). Jeux de données proches, pour comparer ou compléter :

| Jeu de données | Contenu | Utilité pour nous | Licence |
|---|---|---|---|
| **DoseMate** (UMass, CHIL 2024) – https://gitlab.com/umass-smelt-lab/dosemate | IMU 6 axes de montre, 20 participants, prises de médicaments réelles (pilulier ouvert, pilule prise ou non) | idée du protocole ; capteur au poignet, donc pas directement réutilisable | non précisée : vérifier avant usage |
| **OPPORTUNITY** (UCI) – https://archive.ics.uci.edu/dataset/226 | capteurs d'accélération et de rotation **fixés sur 12 objets** de la cuisine, 4 personnes | gestes « saisir / manipuler un objet » mesurés sur l'objet lui-même, comme notre pilulier | CC BY 4.0 |
| **UCI HAPT** – https://archive.ics.uci.edu/dataset/341 | accéléromètre + gyroscope de smartphone à 50 Hz, 30 personnes, marche, escaliers, transitions | exemples de `transport` (téléphone à la ceinture, proche d'un pilulier dans la poche) | voir la page UCI |

Pour les mélanger avec nos données, il faut les mêmes axes, les mêmes unités (m/s², °/s) et la même fréquence (50 Hz). Rééchantillonnez si besoin, et indiquez-le dans le wiki.
