# Partie 2 – TinyML : pilulier connecté et détection de la fibrillation auriculaire

> **Thème : maintien à domicile et autonomie.**
> Le patient porte un ECG (SparkFun AD8232). Une première IA, qui tourne **sur l'ESP32 du Nœud cardiaque**, reconnaît la **fibrillation auriculaire (FA)**. Si elle en détecte une, le système **recommande au patient de prendre la pilule de secours** prescrite par son cardiologue. Une deuxième IA, sur l'**ESP32 du pilulier** (accéléromètre + gyroscope SEN-MPU6050), **vérifie que la pilule a vraiment été prise**. Sinon, une **alarme locale** se déclenche (LED rouge et sirène) et le **médecin est notifié**.

## Compte rendu : les 7 points demandés

| Consigne | Section |
|---|---|
| La thématique et le cas d'usage | [1. Thématique et cas d'usage](#1-thématique-et-cas-dusage) |
| Le schéma de l'architecture mis à jour, avec le bloc TinyML et les nouveaux topics MQTT | [2. Architecture](#2-architecture-mise-à-jour) |
| L'origine des données (source open source ou protocole de collecte) | [3. Origine des données](#3-origine-des-données) |
| Des captures d'Edge Impulse : conception de la chaîne, explorateur de caractéristiques, matrice de confusion | [4. Edge Impulse](#4-edge-impulse--chaîne-caractéristiques-et-matrices-de-confusion) |
| Les performances sur la carte : temps d'inférence, RAM et Flash | [5. Performances sur la carte](#5-performances-sur-la-carte) |
| Le code ESP32 et le flow Node-RED (JSON) mis à jour dans le dépôt | [6. Code et flow Node-RED](#6-code-esp32-et-flow-node-red-dans-le-dépôt) |
| Les limites du système | [7. Limites](#7-limites-du-système) |

Annexes : [A. Matériel et câblage](#a-matériel-et-câblage) · [B. Installation](#b-installation-pas-à-pas) · [C. Démonstration](#c-démonstration-de-bout-en-bout) · [D. Correspondance avec le sujet](#d-correspondance-avec-le-sujet-complet) · [E. Références](#e-références)

Pour aller plus loin : [Tutoriel – IA cardiaque](Tutoriel-IA-cardiaque) (entraînement de l'ESP32 n°1) · [Tutoriel – IA du pilulier](Tutoriel-IA-pilulier) (entraînement de l'ESP32 n°2) · [Les 3 ESP32 et Node-RED](Les-3-ESP32-et-Node-RED) (programmes et flow en détail) · [Journal du projet](Journal-du-projet) (étapes, problèmes et solutions)

---

## 1. Thématique et cas d'usage

**Thématique : maintien à domicile et autonomie des personnes âgées.**

Une personne âgée qui vit seule souffre de **fibrillation auriculaire (FA) paroxystique** : des crises de rythme cardiaque rapide et irrégulier qui commencent et s'arrêtent d'elles-mêmes. C'est le trouble du rythme le plus fréquent chez la personne âgée, et il augmente le risque d'AVC. Son cardiologue lui a prescrit une **« pilule de secours »** à prendre **seulement au début d'une crise** (stratégie *pill-in-the-pocket*, avec de la flécaïnide). En pratique, la personne peut ne pas sentir la crise, oublier la pilule, la prendre deux fois, ou faire tomber son pilulier.

| | |
|---|---|
| **Maladie** | FA paroxystique |
| **Comment on la voit sur l'ECG** | les battements arrivent de façon **irrégulièrement irrégulière** : les intervalles entre deux pics R (intervalles R-R) changent tout le temps, sans motif |
| **Traitement « à la demande »** | un comprimé de **flécaïnide** pris au début de la crise, pour retrouver un rythme normal |
| **Conditions** | stratégie décidée et réglée **uniquement par un cardiologue**, pour des patients sélectionnés, après une première prise surveillée à l'hôpital |

**Ce que fait notre système :**
1. **détecter** la crise sur l'ECG (IA n°1, sur l'ESP32 du Nœud cardiaque) ;
2. **rappeler** la prise : LED rouge qui clignote lentement et « ding-dong » toutes les 3 s (Nœud d'alarme) ;
3. **vérifier** la prise grâce aux gestes faits avec le pilulier (IA n°2, sur l'ESP32 du Nœud pilulier) ;
4. **surveiller** le rythme après la prise ;
5. **alerter** en cas de problème (LED rouge rapide, sirène, notification au médecin) : pilule non prise, deuxième prise, pilulier tombé, FA qui persiste après la prise.

> ⚠️ **Projet pédagogique.** Le système ne pose pas de diagnostic et ne choisit pas de traitement : il rappelle une consigne déjà prescrite et vérifie qu'elle est suivie. Les doses et les indications relèvent du médecin.

---

## 2. Architecture mise à jour

![Architecture TinyML](https://raw.githubusercontent.com/Wiamagnagay/pilulier_fa_seb_complet/main/wiki/images/architecture_pilulier.png)

**Ce qui change par rapport à la partie 1 :**
- **Bloc TinyML** : chaque capteur a son propre ESP32 qui fait tourner **sa propre IA** (Edge Impulse, bibliothèque Arduino int8). Le Raspberry Pi ne fait aucun calcul d'IA : il reçoit les résultats et orchestre le scénario.
- **3 ESP32** : Nœud cardiaque (AD8232 + IA FA), Nœud pilulier (SEN-MPU6050 + IA des gestes), Nœud d'alarme (LED, buzzer, bouton ; il remplace le Nœud de pilotage de la partie 1).
- **Nouvel onglet Node-RED** « TinyML – Pilulier cardiaque », avec sa page de dashboard `/dashboard/pilulier`. Les onglets de la partie 1 ne sont pas modifiés.

**Topics MQTT de la partie 2** (★ = nouveau topic)

| Topic | Émetteur → récepteur | Contenu |
|---|---|---|
| ★ `seb/coeur/resultat` | Nœud cardiaque → Node-RED | `{"classe":"fa","confiance":0.93,"temps_ms":1.4,"bpm":112,"source":"capteur"}` (tous les 2 battements) |
| ★ `seb/coeur/donnees` | Nœud cardiaque → Node-RED | `{"bpm":72,"electrodes":"ok","source":"capteur"}` (toutes les 2 s) |
| ★ `seb/coeur/ecg` | Nœud cardiaque → Node-RED | 25 valeurs d'ECG à 50 Hz (trace sur le dashboard, toutes les 0,5 s) |
| ★ `seb/coeur/demo` | Node-RED → Nœud cardiaque | `fa` / `normal` / `stop` : rejoue un ECG réel du jeu de test |
| ★ `seb/pilulier/resultat` | Nœud pilulier → Node-RED | `{"classe":"prise","confiance":0.94,"temps_ms":14.8,"anomalie":-0.72}` (toutes les 0,5 s) |
| ★ `seb/pilotage/mode` | Node-RED → Nœud d'alarme | `OFF` / `RAPPEL` / `ALARME` (retain) |
| `seb/led_verte/cmd` | Node-RED → Nœud d'alarme | `ON` / `OFF` (retain). Topic de la partie 1, maintenant piloté par l'IA cardiaque : `ON` seulement si elle répond `normal` |
| `seb/bouton` | Nœud d'alarme → Node-RED | `appuye` / `relache` (acquitte les alarmes de tous les onglets) |
| ★ `seb/medecin/notification` | Node-RED → appli du médecin | `{"Heure":"…","Niveau":"URGENT","Message":"…"}` |

---

## 3. Origine des données

### IA cardiaque : jeu de données open source PhysioNet

- **Source : PhysioNet/Computing in Cardiology Challenge 2017** – 8 528 ECG réels à **une dérivation** (comme notre AD8232), de 9 à 61 s, enregistrés à 300 Hz, annotés par des experts : Normal, FA, Autre rythme, Bruité. **Licence Open Data Commons Attribution v1.0** (citation ci-dessous).
  https://physionet.org/content/challenge-2017/1.0.0/
- **Préparation** avec notre script `depot/outils/ecg_vers_edgeimpulse.py` :
  1. rééchantillonnage de 300 à **250 Hz** (la fréquence de l'AD8232 sur l'ESP32) ;
  2. détection des pics R avec **exactement le même détecteur que l'ESP32** (la classe Python est une copie ligne à ligne de `detecteur_r.h` ; sur un ECG réel, les deux versions trouvent les mêmes 493 battements) ;
  3. calcul, pour chaque battement, de `rr` (intervalle R-R en ms) et `drr` (variation par rapport au battement précédent) ;
  4. classes : N → `normal`, A → `fa`, ~ → `bruit` (les « autres rythmes » sont écartés), ECG de moins de 20 battements écartés ;
  5. séparation **80 / 20 au hasard, par enregistrement** : un même patient n'est jamais à la fois dans l'entraînement et dans le test.
- **Données obtenues** (fichier `donnees_ecg/resume.csv`) :

| | normal | fa | bruit | Total |
|---|---|---|---|---|
| Entraînement | 1 138 | 549 | 151 | **1 838 ECG** |
| Test | 281 | 136 | 39 | **456 ECG** |

- Personne dans le groupe n'a de FA : la classe `fa` vient uniquement de PhysioNet. Pour la démonstration, le Nœud cardiaque **rejoue 3 ECG réels du jeu de test** (2 FA, 1 normal, fichier `demo_ecg.h`), jamais vus pendant l'entraînement : le calcul (pics R, intervalles R-R, IA) reste fait sur l'ESP32.

### IA du pilulier : protocole de collecte du groupe

Il n'existe **pas de jeu de données open source** avec un capteur placé **dans un pilulier**. Les jeux les plus proches (DoseMate : montres au poignet ; OPPORTUNITY : capteurs fixés sur des objets de cuisine ; UCI HAPT : smartphone à la ceinture) n'ont ni le même capteur, ni la même position, ni de classe « chute ». Nous avons donc enregistré nos propres données.

| | |
|---|---|
| Capteur | SEN-MPU6050 **collé au fond du pilulier**, toujours dans le même sens, 6 axes (accélération en m/s², rotation en °/s) |
| Réglages | ±8 g, ±500 °/s, filtre passe-bas interne ≈ 21 Hz, **50 Hz** (identiques dans la collecte et dans le programme final) |
| Enregistrement | `collecte_pilulier.ino` sur l'ESP32 n°2 + notre script `depot/outils/enregistrer_gestes.py` (enregistrements de 10 s, label dans le nom du fichier). Le script remplace le *data forwarder* d'Edge Impulse, qui ne s'installait pas sur les PC de l'école sans droits administrateur |
| Pilules | des bonbons dans les compartiments ; chutes sur un coussin |
| Quantité | **21 min 1 s** de données d'entraînement, soit **4 457 fenêtres** de 2 s ; séparation automatique ≈ 80 / 20 à l'import |
| Personnes | ✏️ À compléter : qui a enregistré quels gestes |

| Classe | Protocole |
|---|---|
| `repos` | pilulier posé ; de temps en temps taper sur la table, poser une tasse à côté, faire glisser un peu la boîte |
| `prise` | prendre le pilulier, ouvrir un compartiment (en changeant de compartiment), verser un bonbon dans la main, refermer, reposer |
| `transport` | marcher en le tenant, le mettre dans une poche ou un sac, monter un escalier |
| `chute` | le lâcher sur un coussin depuis la table ou la main (à plat, sur le côté, à l'envers) ; chaque enregistrement est ensuite découpé (*Split sample*, 2 s) autour de l'impact |

![Enregistrement des chutes avec le script](https://raw.githubusercontent.com/Wiamagnagay/pilulier_fa_seb_complet/main/wiki/images/collecte_pilulier_script.png)

*Enregistrement des chutes : un fichier JSON au format Edge Impulse par enregistrement de 10 s.*

---

## 4. Edge Impulse : chaîne, caractéristiques et matrices de confusion

### 4.1 IA cardiaque (projet `ecg_fa_seb`)

**Conception de la chaîne (impulse)**

| Bloc | Réglages |
|---|---|
| Données | 2 axes par battement : `rr`, `drr` (1 valeur par battement, fréquence « nominale » 1 Hz) |
| Fenêtre | **20 battements** (20 000 ms), décalage de 2 battements (2 000 ms), sans zero-padding |
| Traitement du signal | **Flatten**, échelle 0,001 (ms → s) : moyenne, min, max, RMS, écart-type, asymétrie, aplatissement → **14 caractéristiques** |
| Classifieur | réseau dense : 14 → **20 → 10** → 3 classes ; 100 époques, taux d'apprentissage 0,0005, lot de 32, validation 20 %, *auto-weight classes* |
| Déploiement | bibliothèque Arduino, cible ESP32, **int8** + compilateur EON |

> ✏️ À compléter : capture de la page **Impulse design → Create impulse** → `images/ia_coeur_impulse.png`

**Explorateur de caractéristiques**

![Feature explorer – IA cardiaque](https://raw.githubusercontent.com/Wiamagnagay/pilulier_fa_seb_complet/main/wiki/images/ia_coeur_features.png)

Les ECG `normal` (vert) forment un groupe serré : le rythme est régulier, donc `drr` reste proche de 0 et la moyenne de `rr` est stable. Les ECG `fa` (orange) sont beaucoup plus étalés, avec des `rr` plus courts (cœur plus rapide) et irréguliers. Les ECG `bruit` (bleu) sont dispersés et chevauchent en partie la FA : les faux battements créés par le bruit rendent eux aussi les intervalles irréguliers.

**Entraînement – matrice de confusion (validation, int8) : précision 88,8 %, perte 0,37**

![Entraînement – IA cardiaque](https://raw.githubusercontent.com/Wiamagnagay/pilulier_fa_seb_complet/main/wiki/images/ia_coeur_entrainement.png)

**Test sur 456 ECG jamais vus – matrice de confusion : précision 86,79 %** (version float32 ; `uncertain` = aucune classe au-dessus du seuil de confiance)

![Test – IA cardiaque](https://raw.githubusercontent.com/Wiamagnagay/pilulier_fa_seb_complet/main/wiki/images/ia_coeur_test.png)

| Réalité ↓ / prédiction → | bruit | fa | normal | incertain | F1 |
|---|---|---|---|---|---|
| bruit | **84,6 %** | 4,7 % | 1,4 % | 9,2 % | 0,74 |
| fa | 5,3 % | **84,9 %** | 2,9 % | 6,9 % | 0,90 |
| normal | 4,8 % | 1,7 % | **88,6 %** | 4,9 % | 0,93 |

**Analyse :**
- **La FA est bien détectée** : 84,9 % des fenêtres de FA sont reconnues. Seulement 2,9 % sont prises pour un rythme normal, ce qui est l'erreur la plus grave (crise manquée).
- **Peu de fausses alertes** : seulement 1,7 % des fenêtres normales sont classées FA. Le scénario exige en plus 2 résultats FA de suite à au moins 80 % de confiance.
- **`bruit` est la classe la plus faible** (F1 0,59 en validation, 0,74 en test) : c'est la plus petite (190 ECG), et le bruit ressemble à la FA puisque les deux rendent les intervalles irréguliers. Une FA prise pour du bruit retarde le rappel, mais ne déclenche pas de fausse alarme.
- **Validation et test proches** (88,8 % et 86,8 %), AUC de 0,97 : le modèle généralise à des patients jamais vus.

### 4.2 IA du pilulier (projet `pilulier_seb`)

**Conception de la chaîne (impulse)**

| Bloc | Réglages |
|---|---|
| Données | 6 axes (accX, accY, accZ, gyrX, gyrY, gyrZ) à 50 Hz |
| Fenêtre | **2 000 ms** (100 échantillons × 6 axes), décalage de 200 ms, zero-padding (chutes découpées à 2 s) |
| Traitement du signal | **Spectral Analysis** : filtre passe-bas 10 Hz (ordre 6), FFT de 64 points, logarithme du spectre → **108 caractéristiques** |
| Classifieur | réseau dense : 108 → **20 → 10** → 4 classes ; 60 époques, taux d'apprentissage 0,0005, lot de 32, validation 20 %, *auto-weight classes* |
| Anomalies | **K-means** sur les RMS suggérés par Edge Impulse : score > 0,3 = geste jamais vu |
| Déploiement | bibliothèque Arduino, cible ESP32, **int8** + compilateur EON |

Le menu de gauche montre la chaîne complète : *Create impulse → Spectral features → Classifier → Anomaly detection*.

> ✏️ À compléter : capture de la page **Impulse design → Create impulse** → `images/ia_pilulier_impulse.png`

**Explorateur de caractéristiques** (21 min de données, 4 457 fenêtres)

![Feature explorer – IA du pilulier](https://raw.githubusercontent.com/Wiamagnagay/pilulier_fa_seb_complet/main/wiki/images/ia_pilulier_features.png)

`repos` (vert) forme des groupes isolés : le pilulier ne bouge pas. `chute` (bleu) est à part grâce à l'énergie très forte de l'impact. `prise` (orange) et `transport` (rouge) se chevauchent en partie : dans les deux cas, on soulève et on déplace la boîte.

**Entraînement – réseau et matrice de confusion (validation, float32) : précision 97,2 %, perte 0,08**

![Entraînement – IA du pilulier](https://raw.githubusercontent.com/Wiamagnagay/pilulier_fa_seb_complet/main/wiki/images/ia_pilulier_entrainement.png)

![Métriques de validation – IA du pilulier](https://raw.githubusercontent.com/Wiamagnagay/pilulier_fa_seb_complet/main/wiki/images/ia_pilulier_validation.png)

**Détection d'anomalies (K-means)**

![Anomalies – IA du pilulier](https://raw.githubusercontent.com/Wiamagnagay/pilulier_fa_seb_complet/main/wiki/images/ia_pilulier_anomalie.png)

**Test sur des gestes jamais vus – matrice de confusion : précision 94,0 %** (float32)

![Test – IA du pilulier](https://raw.githubusercontent.com/Wiamagnagay/pilulier_fa_seb_complet/main/wiki/images/ia_pilulier_test.png)

![Matrice de confusion – IA du pilulier](https://raw.githubusercontent.com/Wiamagnagay/pilulier_fa_seb_complet/main/wiki/images/ia_pilulier_confusion.png)

| Réalité ↓ / prédiction → | chute | prise | repos | transport | anomalie | F1 |
|---|---|---|---|---|---|---|
| chute | **90,9 %** | 4,5 % | 0 % | 0 % | 4,5 % | 0,95 |
| prise | 0 % | **88,4 %** | 0 % | 9,5 % | 2,1 % | 0,90 |
| repos | 0 % | 0 % | **100 %** | 0 % | 0 % | 1,00 |
| transport | 0 % | 2,7 % | 0 % | **93,9 %** | 3,4 % | 0,95 |

**Analyse :**
- **`repos` est reconnu à 100 %** : aucune fausse alerte quand le pilulier est simplement posé, ce qui est le cas le plus fréquent.
- **La principale confusion est `prise` → `transport` (9,5 %)**, comme prévu. Elle n'empêche pas la confirmation : une prise dure plusieurs secondes et l'IA analyse une fenêtre toutes les 0,5 s ; il suffit de 2 fenêtres « prise » de suite.
- **`chute` : 90,9 %**. Le jeu de test contient environ 22 chutes, donc chaque erreur compte pour 4,5 %. Une chute a été signalée comme **anomalie** (score 0,41) : elle ne ressemblait à aucune chute de l'entraînement (autre angle ou autre surface).
- **Validation et test proches** (97,2 % et 94,0 %), AUC de 0,98 en test : le modèle généralise bien.

---

## 5. Performances sur la carte

### Estimations d'Edge Impulse (cible ESP32 240 MHz, compilateur EON)

**IA cardiaque – int8**

![Performances int8 – IA cardiaque](https://raw.githubusercontent.com/Wiamagnagay/pilulier_fa_seb_complet/main/wiki/images/ia_coeur_int8.png)

**IA du pilulier – float32 et int8**

![Performances float32 – IA du pilulier](https://raw.githubusercontent.com/Wiamagnagay/pilulier_fa_seb_complet/main/wiki/images/ia_pilulier_float32.png)

![Performances int8 – IA du pilulier](https://raw.githubusercontent.com/Wiamagnagay/pilulier_fa_seb_complet/main/wiki/images/ia_pilulier_int8.png)

| | IA cardiaque (int8) | IA du pilulier (float32) | IA du pilulier (int8) |
|---|---|---|---|
| Temps estimé (traitement du signal + réseau) | 1 ms | 52 ms (50 + 2) | 51 ms (50 + 1) |
| RAM | 1,3 Ko | 3,2 Ko | 3,2 Ko |
| Flash du réseau | 14,1 Ko | 20,1 Ko | 16,4 Ko |
| Précision (test) | 86,8 % (float32) | 94,00 % | 93,22 % |

**Choix de l'int8 pour les deux modèles** : pour le pilulier, l'int8 utilise **18 % de flash en moins** pour **moins d'un point de précision perdu**. Le temps ne change presque pas, car il vient surtout du traitement du signal (Spectral Analysis), qui n'est pas quantifié.

### Mesures sur les ESP32

**Nœud pilulier** – moniteur série (une ligne `[IA]` toutes les 0,5 s) :

![Inférence sur l'ESP32 – IA du pilulier](https://raw.githubusercontent.com/Wiamagnagay/pilulier_fa_seb_complet/main/wiki/images/ia_pilulier_serial.png)

On voit le pilulier transporté (`transport` 0,96 à 0,99), posé (`repos` 1,00), puis lâché (`chute` 1,00). Les fenêtres suivantes mélangent l'impact et le moment où on ramasse le pilulier (confiances de 0,5 à 0,9). C'est ce qui nous a fait changer la règle de la chute dans Node-RED : **une seule** fenêtre `chute` sûre suffit à déclencher l'alarme.

| | IA cardiaque (ESP32 n°1) | IA du pilulier (ESP32 n°2) |
|---|---|---|
| **Temps d'inférence mesuré** (ligne `[IA]`) | ✏️ ……… ms | **14,8 ms** (traitement du signal 13 ms + réseau 1 ms) |
| Estimation Edge Impulse | 1 ms | 51 ms |
| Fréquence d'analyse | tous les 2 battements | toutes les 0,5 s |
| **Flash** du programme complet (fin de compilation dans l'IDE Arduino) | ✏️ ……… octets (…… %) | ✏️ ……… octets (…… %) |
| **RAM** des variables globales (fin de compilation) | ✏️ ……… octets | ✏️ ……… octets |
| RAM libre et Flash utilisée en fonctionnement (ligne `[PERF]`, toutes les 30 s) | ✏️ ……… octets | ✏️ ……… octets |

Le temps mesuré sur la carte (14,8 ms) est plus court que l'estimation d'Edge Impulse (51 ms), qui est volontairement prudente.

> ✏️ À compléter : capture du moniteur série du Nœud cardiaque (lignes `[IA]` et `[PERF]`) → `images/ia_coeur_serial.png`, et les deux messages de fin de compilation de l'IDE Arduino (« Le croquis utilise … octets » et « Les variables globales utilisent … octets »).

---

## 6. Code ESP32 et flow Node-RED dans le dépôt

Tout est dans le dépôt : https://github.com/Wiamagnagay/pilulier_fa_seb_complet. Chaque programme est expliqué en détail sur la page [Les 3 ESP32 et Node-RED](Les-3-ESP32-et-Node-RED).

| Fichier | Rôle |
|---|---|
| [`depot/code/esp32_cardiaque/`](https://github.com/Wiamagnagay/pilulier_fa_seb_complet/tree/main/depot/code/esp32_cardiaque) | **ESP32 n°1** : ECG à 250 Hz, détection des pics R (`detecteur_r.h`), IA FA, MQTT, mode démo (`demo_ecg.h`). FreeRTOS : `tacheECG` (cœur 1, prio 3), `tacheIA` (cœur 1, prio 1), `tacheMQTT` (cœur 0). Électrodes surveillées par LO+/LO- avec anti-rebond de 0,2 s |
| [`depot/code/esp32_pilulier/`](https://github.com/Wiamagnagay/pilulier_fa_seb_complet/tree/main/depot/code/esp32_pilulier) | **ESP32 n°2** : SEN-MPU6050 à 50 Hz dans un tampon circulaire, IA des gestes + anomalies toutes les 0,5 s, MQTT. Relance automatique du capteur si le bus I2C se bloque après un choc |
| [`depot/code/esp32_alarme/`](https://github.com/Wiamagnagay/pilulier_fa_seb_complet/tree/main/depot/code/esp32_alarme) | **ESP32 n°3** : LED verte (rythme normal), LED rouge + buzzer passif (ding-dong du rappel, sirène de l'alarme), bouton d'acquittement, test du montage au démarrage |
| [`depot/code/collecte_ecg/`](https://github.com/Wiamagnagay/pilulier_fa_seb_complet/tree/main/depot/code/collecte_ecg), [`collecte_pilulier/`](https://github.com/Wiamagnagay/pilulier_fa_seb_complet/tree/main/depot/code/collecte_pilulier), [`test_ad8232/`](https://github.com/Wiamagnagay/pilulier_fa_seb_complet/tree/main/depot/code/test_ad8232) | programmes de collecte et de test des capteurs |
| [`depot/outils/`](https://github.com/Wiamagnagay/pilulier_fa_seb_complet/tree/main/depot/outils) | `ecg_vers_edgeimpulse.py` (PhysioNet → Edge Impulse + `demo_ecg.h`) et `enregistrer_gestes.py` (gestes → Edge Impulse) |
| [`depot/node-red/flow_tinyml_pilulier.json`](https://github.com/Wiamagnagay/pilulier_fa_seb_complet/blob/main/depot/node-red/flow_tinyml_pilulier.json) | **flow Node-RED** de la partie 2 (à importer, puis Déployer) |

Les identifiants WiFi et l'adresse du broker sont remplacés par `xxxx` et `192.168.X.X` dans le dépôt : chacun les remplit sur son PC avant de téléverser.

### Flow Node-RED

![Flow Node-RED](https://raw.githubusercontent.com/Wiamagnagay/pilulier_fa_seb_complet/main/wiki/images/flow_pilulier.png)

**États du scénario** (nœud « Scénario de traitement »)

| État | Comment on y arrive | Ce qui se passe |
|---|---|---|
| SURVEILLANCE | au démarrage, après une alarme acquittée ou à la fin du suivi | LED verte = rythme normal |
| PRISE RECOMMANDÉE | `fa` ≥ 80 % sur **2 résultats de suite** (vote) | rappel : LED rouge lente + « ding-dong ». Consigne et compte à rebours sur le dashboard. Notification « INFO » au médecin |
| SUIVI | geste `prise` ≥ 80 % sur **2 fenêtres de suite** pendant le délai | rappel arrêté, prise notée dans l'historique, rythme surveillé pendant la durée du suivi |
| ALARME | pilule non prise dans le délai · **2e prise** pendant le suivi (nouveau geste après au moins 5 s sans fenêtre `prise`) · **pilulier tombé** (`chute` ≥ 80 % sur une fenêtre) · **FA encore présente** à la fin du suivi | LED rouge rapide + sirène, popup, notification « URGENT » ou « IMPORTANT » au médecin |
| (acquittement) | bouton du boîtier ou bouton du dashboard | retour en SURVEILLANCE, pas de nouvelle recommandation pendant la durée du délai |

**Dashboard `/dashboard/pilulier`**

| Zone | Contenu |
|---|---|
| Patient | pouls, état des électrodes, **trace ECG en direct** (10 s) |
| IA sur les ESP32 | classe, confiance et temps d'inférence de chaque IA ; message si une IA ne répond plus |
| Traitement | état, consigne au patient, bouton « Acquitter l'alarme » |
| Réglages | seuil FA, nombre de résultats FA de suite, délai pour prendre la pilule, seuil des gestes, durée du suivi |
| Historique | 15 derniers événements |
| Notifications au médecin | 10 dernières notifications (aussi envoyées sur `seb/medecin/notification`) |
| Démo | rejouer une FA réelle, un ECG normal, revenir au capteur |

Des nœuds **TEST** permettent de vérifier tout le scénario sans ESP32. Chaque clic envoie 5 résultats très rapprochés (50 ms), pour que le test marche même quand les vrais ESP32 envoient leurs résultats en même temps.

> ✏️ À compléter : capture du dashboard pendant la démo → `images/dashboard_pilulier.png`

---

## 7. Limites du système

**Limites médicales**
- **Pas un dispositif médical** : l'AD8232 n'est pas un ECG certifié, et le modèle peut manquer une FA (2,9 % des fenêtres de FA classées normales en test) ou en voir une à tort (1,7 % des fenêtres normales).
- **FA jamais testée en vrai sur notre capteur** : la classe `fa` vient uniquement de PhysioNet (un autre appareil). Sur la carte, la FA n'est montrée qu'en rejouant des ECG réels du jeu de test.
- **Confusions possibles** : des extrasystoles fréquentes ou un signal bruité rendent aussi les intervalles R-R irréguliers. La classe `bruit` est la plus faible (F1 0,74 en test), d'où le vote sur 2 résultats et le seuil de 80 %.
- **Port des électrodes en continu** : peu réaliste au quotidien (une montre ou un patch ECG serait plus adapté). Si une électrode se décolle, l'analyse se met en pause et la LED verte s'éteint.

**Limites du pilulier**
- **Le pilulier vérifie un geste, pas l'ingestion** : la personne peut sortir la pilule sans l'avaler.
- **Données limitées** : 21 min de gestes, un seul pilulier, une seule position du capteur, peu de personnes. Un autre pilulier ou une autre personne peuvent faire baisser la précision.
- **Confusion `prise` / `transport`** (9,5 % des fenêtres de prise en test) : compensée par la règle des 2 fenêtres de suite et par l'écart de 5 s entre deux gestes.
- **Fils entre le pilulier et l'ESP32** : pendant la collecte, le MPU6050 a cessé de répondre après 26 chutes (fil desserré ou bus I2C bloqué par le choc). Nous avons ajouté une relance automatique du capteur, mais un vrai produit aurait l'ESP32 et une batterie **dans** le pilulier.

**Limites techniques**
- **Délais de démonstration courts** (2 min pour prendre la pilule, 2 min de suivi). En vrai, ils seraient fixés par le médecin.
- **Réseau** : sans WiFi ou sans Raspberry, pas de scénario ni d'alarme. Le broker MQTT n'a ni mot de passe ni chiffrement (TLS) : acceptable en TP, pas pour des données de santé réelles.
- **Seuils réglés à la main** (80 %, 2 résultats, 5 s) sur nos essais : ils mériteraient une validation sur plus de données.

---

## A. Matériel et câblage

| Élément | Rôle |
|---|---|
| 3 × ESP32 FireBeetle (DFR0478) | un capteur et une IA par carte, plus une carte pour les alarmes |
| SparkFun AD8232 (SEN-12650) + 3 électrodes | ECG à 1 dérivation |
| SEN-MPU6050 | accéléromètre + gyroscope, collé au fond du pilulier |
| Pilulier + bonbons | les bonbons remplacent les médicaments pendant les essais |
| LED rouge, LED verte, 2 résistances de 220 Ω, buzzer passif, bouton poussoir | Nœud d'alarme (même montage que la partie 1) |
| Raspberry Pi | Mosquitto + Node-RED |

### Nœud cardiaque et Nœud pilulier
![Câblage des capteurs](https://raw.githubusercontent.com/Wiamagnagay/pilulier_fa_seb_complet/main/wiki/images/schema_capteurs.png)

| AD8232 | ESP32 n°1 | | SEN-MPU6050 | ESP32 n°2 |
|---|---|---|---|---|
| 3.3V | 3V3 | | VCC | 3V3 |
| GND | GND | | GND | GND |
| OUTPUT | IO36 (A0) | | SDA | IO21 |
| LO+ | IO34 (A2) | | SCL | IO22 |
| LO- | IO35 (A3) | | AD0 | non branché ou GND (adresse 0x68) |

- Pour l'ECG, on utilise IO36, IO34 et IO35 parce que ce sont des entrées de l'**ADC1** : l'ADC2 ne fonctionne pas quand le WiFi est actif.
- **Électrodes** : rouge (RA) sous la clavicule droite, jaune (LA) sous la clavicule gauche, verte (RL) en bas à droite du ventre.
- **Sécurité** : pendant qu'une personne porte les électrodes, l'ESP32 est alimenté par un **ordinateur portable sur batterie** (ou une batterie externe), jamais par un appareil branché au secteur.

### Nœud d'alarme
![Câblage du Nœud d'alarme](https://raw.githubusercontent.com/Wiamagnagay/pilulier_fa_seb_complet/main/wiki/images/schema_alarme.png)

LED rouge : IO25 → 220 Ω → LED → GND. LED verte : IO27 → 220 Ω → LED → GND. Buzzer : IO23 → buzzer → GND. Bouton : IO26 → bouton → GND (résistance de tirage interne).

| Sortie | Signification |
|---|---|
| LED verte allumée | rythme cardiaque **normal** (IA cardiaque = `normal`), dans tous les modes. Éteinte si FA, signal bruité, électrodes décollées ou plus de résultat depuis 20 s |
| LED rouge lente + « ding-dong » toutes les 3 s | RAPPEL : prenez votre pilule |
| LED rouge rapide + **sirène** (son qui monte et descend) | ALARME |

Au démarrage, l'ESP32 teste le montage : LED rouge 1 s, LED verte 1 s, sirène 1 s, avec un message dans le moniteur série. Le buzzer est **passif** (`BUZZER_PASSIF 1`) : l'ESP32 lui envoie une fréquence qui varie (sinon il ne fait que des clics).

> ✏️ À compléter : photo du montage complet → `images/photo_montage_tinyml.jpg`

---

## B. Installation pas à pas

1. **Raspberry** : importer `depot/node-red/flow_tinyml_pilulier.json` dans Node-RED (**Menu → Importer**), puis **Déployer**. Ouvrir `http://<IP-Raspberry>:1880/dashboard/pilulier`.
2. **Nœud d'alarme** : téléverser `esp32_alarme.ino` (WiFi + IP de la Raspberry). Tester avec les boutons TEST du flow.
3. **IA du pilulier** : suivre le [Tutoriel – IA du pilulier](Tutoriel-IA-pilulier), puis téléverser `esp32_pilulier.ino`.
4. **IA cardiaque** : suivre le [Tutoriel – IA cardiaque](Tutoriel-IA-cardiaque), copier `demo_ecg.h`, puis téléverser `esp32_cardiaque.ino`.
5. Bibliothèques Arduino : **PubSubClient** + la bibliothèque `.zip` de chaque projet Edge Impulse (une par carte).

---

## C. Démonstration de bout en bout

1. Électrodes posées : le dashboard affiche le pouls, la trace ECG et `normal` ; la LED verte est allumée. Si la personne bouge beaucoup : `bruit`, pas d'alarme.
2. **Démo → « Rejouer une FA réelle »** : le Nœud cardiaque analyse un ECG de FA du jeu de test PhysioNet. L'IA répond `fa`, la LED verte s'éteint, la LED rouge clignote lentement avec un « ding-dong », et le dashboard affiche « prenez la pilule prescrite ».
3. On ouvre le pilulier et on prend un bonbon : l'IA du pilulier répond `prise`, la prise est confirmée et le rappel s'arrête.
4. On repose le pilulier au moins 5 s, puis on reprend un bonbon : alarme « deuxième prise » (sirène), puis acquittement avec le bouton.
5. On fait tomber le pilulier sur un coussin : alarme « pilulier tombé ».
6. On relance une FA sans prendre la pilule : alarme « pilule non prise » à la fin du délai, et notification URGENT au médecin.
7. Moniteurs série : classe, confiance et temps d'inférence de chaque IA.

---

## D. Correspondance avec le sujet complet

| Consigne | Où |
|---|---|
| Données réelles, source citée ou protocole décrit | section 3 (PhysioNet 2017 cité avec sa licence ; protocole de collecte des gestes) |
| Au moins 3 classes dont une normale, séparation ~80/20 | `normal`/`fa`/`bruit` ; `repos`/`prise`/`transport`/`chute` ; 80/20 dans les deux projets |
| Chaîne complète fenêtre → traitement du signal → classifieur | section 4 |
| Précision + matrice de confusion commentées | section 4 |
| Inférence en temps réel sur la carte, Serial (classe, confiance, temps) | section 5, lignes `[IA]` |
| Résultat en JSON par MQTT | `seb/coeur/resultat`, `seb/pilulier/resultat` |
| Nouvel onglet Node-RED, classe + confiance + historique | section 6 |
| Alarme au-dessus d'un seuil, visible sur le dashboard et la LED, acquittée par le bouton | section 6 |
| Schéma d'architecture avec le bloc TinyML et les topics | section 2 |
| Performances sur la carte (temps, RAM, Flash) | section 5 |
| Bonus : détection d'anomalie | K-means dans l'IA du pilulier |
| Bonus : données ou personne jamais vues | jeu de test PhysioNet (patients jamais vus) ; ✏️ essais du pilulier par une personne hors du groupe, si réalisés |
| Bonus : vote sur plusieurs fenêtres | 2 résultats FA et 2 fenêtres de geste de suite, réglables |
| Bonus : combiner plusieurs capteurs | ECG + mouvements du pilulier dans le même scénario |

---

## E. Références

- Clifford G. D., Liu C., Moody B., Lehman L., Silva I., Li Q., Johnson A., Mark R. G. *AF Classification from a Short Single Lead ECG Recording: the PhysioNet/Computing in Cardiology Challenge 2017*. Computing in Cardiology, 2017. Données : https://physionet.org/content/challenge-2017/1.0.0/ (licence ODC-By 1.0), et la citation standard de PhysioNet (Goldberger et al., *Circulation*, 2000).
- Moody G. B., Mark R. G. *A new method for detecting atrial fibrillation using R-R intervals*. Computers in Cardiology, 1983.
- Stratégie « pill-in-the-pocket » à la flécaïnide (exemple de protocole hospitalier, NHS Greater Glasgow & Clyde) : https://rightdecisions.scot.nhs.uk/ggc-clinical-guidelines/cardiovascular-disease/medical-management/flecainide-pill-in-the-pocket-pitp-1185
- SparkFun AD8232 Hookup Guide : https://learn.sparkfun.com/tutorials/ad8232-heart-rate-monitor-hookup-guide
- Edge Impulse, documentation : https://docs.edgeimpulse.com/
