# Partie 2 – TinyML : pilulier connecté et détection de la fibrillation auriculaire

> **Thème : maintien à domicile et autonomie.**
> Le patient porte un ECG (SparkFun AD8232). Une première IA, qui tourne **sur l'ESP32 du Nœud cardiaque**, reconnaît la **fibrillation auriculaire (FA)**. Si elle en détecte une, le système **recommande au patient de prendre la pilule de secours** prescrite par son cardiologue. Une deuxième IA, sur l'**ESP32 du pilulier** (accéléromètre + gyroscope SEN-MPU6050), **vérifie que la pilule a vraiment été prise**. Sinon, une **alarme locale** se déclenche (LED et buzzer) et le **médecin est notifié**.

> ✏️ **Les passages « À compléter » sont à remplir avec VOS résultats réels** (captures Edge Impulse, chiffres affichés par les cartes).

---

## Sommaire
1. [Cas d'usage](#1-cas-dusage)
2. [Maladie et traitement choisis](#2-maladie-et-traitement-choisis)
3. [Architecture](#3-architecture)
4. [Matériel et câblage](#4-matériel-et-câblage)
5. [Les deux IA en bref](#5-les-deux-ia-en-bref)
6. [Origine des données](#6-origine-des-données)
7. [Scénario et dashboard Node-RED](#7-scénario-et-dashboard-node-red)
8. [Installation pas à pas](#8-installation-pas-à-pas)
9. [Résultats et performances sur les cartes](#9-résultats-et-performances-sur-les-cartes)
10. [Démonstration de bout en bout](#10-démonstration-de-bout-en-bout)
11. [Correspondance avec les consignes](#11-correspondance-avec-les-consignes)
12. [Limites du système](#12-limites-du-système)
13. [Fichiers du dépôt et références](#13-fichiers-du-dépôt-et-références)

Tutoriels détaillés (de la création du projet Edge Impulse jusqu'au modèle sur la carte) :
- [Tutoriel – IA cardiaque (FA)](Tutoriel-IA-cardiaque)
- [Tutoriel – IA du pilulier (gestes)](Tutoriel-IA-pilulier)

---

## 1. Cas d'usage

Une personne âgée qui vit seule souffre de **FA paroxystique** : des crises de rythme cardiaque rapide et irrégulier qui commencent et s'arrêtent d'elles-mêmes. Son cardiologue lui a prescrit une « pilule de secours » à prendre **seulement au début d'une crise**. En pratique, la personne peut ne pas sentir la crise, oublier la pilule, la prendre deux fois, ou faire tomber son pilulier.

Notre système :
1. **détecte** la crise sur l'ECG (IA n°1, Nœud cardiaque) ;
2. **rappelle** la prise : LED verte qui clignote et petit bip (Nœud d'alarme) ;
3. **vérifie** la prise grâce aux gestes faits avec le pilulier (IA n°2, Nœud pilulier) ;
4. **surveille** le rythme après la prise ;
5. **alerte** en cas de problème (LED rouge, buzzer, notification au médecin) : pilule non prise, deuxième prise, pilulier tombé, FA qui persiste.

---

## 2. Maladie et traitement choisis

| | |
|---|---|
| **Maladie** | Fibrillation auriculaire (FA) paroxystique : trouble du rythme le plus fréquent chez la personne âgée |
| **Comment on la voit sur l'ECG** | les battements arrivent de façon **irrégulièrement irrégulière** : les intervalles entre deux pics R (intervalles R-R) changent tout le temps, sans motif |
| **Traitement « à la demande »** | stratégie de la **« pilule dans la poche »** (*pill-in-the-pocket*) : un comprimé de **flécaïnide** pris au début de la crise, pour retrouver un rythme normal |
| **Conditions** | stratégie décidée et réglée **uniquement par un cardiologue**, pour des patients sélectionnés (sans maladie cardiaque structurelle), après une première prise surveillée à l'hôpital |

> ⚠️ **Projet pédagogique.** Le système ne pose pas de diagnostic et ne choisit pas de traitement : il rappelle une consigne déjà prescrite et vérifie qu'elle est suivie. Les doses et les indications relèvent du médecin.

---

## 3. Architecture

![Architecture TinyML](images/architecture_pilulier.png)

**Topics MQTT de la partie 2**

| Topic | Émetteur → récepteur | Contenu |
|---|---|---|
| `seb/coeur/resultat` | Nœud cardiaque → Node-RED | `{"classe":"fa","confiance":0.93,"temps_ms":1.4,"bpm":112,"source":"capteur"}` (tous les 2 battements) |
| `seb/coeur/donnees` | Nœud cardiaque → Node-RED | `{"bpm":72,"electrodes":"ok","source":"capteur"}` (toutes les 2 s) |
| `seb/coeur/ecg` | Nœud cardiaque → Node-RED | 25 valeurs d'ECG à 50 Hz (trace sur le dashboard, toutes les 0,5 s) |
| `seb/coeur/demo` | Node-RED → Nœud cardiaque | `fa` / `normal` / `stop` : rejoue un ECG réel du jeu de test |
| `seb/pilulier/resultat` | Nœud pilulier → Node-RED | `{"classe":"prise","confiance":0.94,"temps_ms":11.8,"anomalie":0.12}` (toutes les 0,5 s) |
| `seb/pilotage/mode` | Node-RED → Nœud d'alarme | `OFF` / `RAPPEL` / `ALARME` (retain) |
| `seb/bouton` | Nœud d'alarme → Node-RED | `appuye` / `relache` (acquittement) |
| `seb/medecin/notification` | Node-RED → appli du médecin | `{"Heure":"…","Niveau":"URGENT","Message":"…"}` |

---

## 4. Matériel et câblage

| Élément | Rôle |
|---|---|
| 3 × ESP32 FireBeetle (DFR0478) | un capteur et une IA par carte, plus une carte pour les alarmes |
| SparkFun AD8232 (SEN-12650) + 3 électrodes | ECG à 1 dérivation |
| SEN-MPU6050 | accéléromètre + gyroscope, collé au fond du pilulier |
| Pilulier + bonbons (Tic Tac) | les bonbons remplacent les médicaments pendant les essais |
| LED rouge, LED verte, 2 résistances de 220 Ω, buzzer, bouton poussoir | Nœud d'alarme (même montage que la partie 1) |
| Raspberry Pi | Mosquitto + Node-RED |

### Nœud cardiaque et Nœud pilulier
![Câblage des capteurs](images/schema_capteurs.png)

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
![Câblage du Nœud d'alarme](images/schema_alarme.png)

LED rouge : IO25 → 220 Ω → LED → GND. LED verte : IO27 → 220 Ω → LED → GND. Buzzer : IO23 → buzzer → GND. Bouton : IO26 → bouton → GND (résistance de tirage interne).

> ✏️ À compléter : photo du montage complet → `images/photo_montage_tinyml.jpg`

---

## 5. Les deux IA en bref

| | IA n°1 – FA (Nœud cardiaque) | IA n°2 – gestes (Nœud pilulier) |
|---|---|---|
| Capteur | AD8232, 250 Hz | SEN-MPU6050, 6 axes, 50 Hz |
| Avant le modèle | détection des pics R sur la carte (`detecteur_r.h`) → intervalle R-R de chaque battement | aucun : données brutes |
| Fenêtre | 20 derniers battements, 2 axes : `rr` et `drr` (variation d'un battement à l'autre) | 2 s (100 échantillons × 6 axes), glissante toutes les 0,5 s |
| Traitement du signal (Edge Impulse) | **Flatten** : moyenne, min, max, RMS, écart-type, asymétrie, aplatissement | **Spectral Analysis** : filtre + FFT + statistiques par axe |
| Classifieur | réseau de neurones dense (20 → 10) | réseau de neurones dense (20 → 10) + **K-means** (anomalies) |
| Classes | `normal`, `fa` (**critique**), `bruit` | `repos`, `prise`, `transport`, `chute` (**critique**) |
| Données | **open source** : PhysioNet/CinC Challenge 2017 + ECG du groupe | **collecte du groupe** avec le capteur branché sur l'ESP32 |
| Tutoriel | [Tutoriel – IA cardiaque](Tutoriel-IA-cardiaque) | [Tutoriel – IA du pilulier](Tutoriel-IA-pilulier) |

**Pourquoi une IA par ESP32 ?** Une bibliothèque Arduino Edge Impulse contient tout le moteur d'inférence. Deux bibliothèques dans le même programme provoquent des conflits de noms à la compilation. Avec un capteur et un modèle par carte, chaque nœud est indépendant, et une panne d'un nœud n'arrête pas l'autre.

**Pourquoi les intervalles R-R pour la FA ?** C'est la méthode classique de détection de la FA (Moody et Mark, 1983). Elle se base sur le rythme et pas sur la forme exacte de l'ECG, donc elle marche aussi bien avec l'appareil du Challenge 2017 qu'avec notre AD8232. Le **même détecteur de pics R** est utilisé pour préparer les données d'entraînement (script Python) et sur l'ESP32 (fichier C++ identique). Nous avons vérifié sur un ECG réel que les deux versions trouvent exactement les mêmes battements.

---

## 6. Origine des données

### IA cardiaque : open source + collecte du groupe
- **PhysioNet/Computing in Cardiology Challenge 2017** : 8 528 ECG réels à une dérivation (de 9 à 61 s, 300 Hz), annotés Normal, FA, Autre rythme ou Bruité. Licence : Open Data Commons Attribution v1.0.
  Source : https://physionet.org/content/challenge-2017/1.0.0/
  À citer : Clifford G. D., Liu C., Moody B., Lehman L., Silva I., Li Q., Johnson A., Mark R. G. *AF Classification from a Short Single Lead ECG Recording: the PhysioNet/Computing in Cardiology Challenge 2017*. Computing in Cardiology, 2017. Et la citation standard de PhysioNet.
- **ECG du groupe** (AD8232 sur l'ESP32 n°1) : classes `normal` (au repos) et `bruit` (mouvements, électrode mal collée). Protocole dans le [tutoriel](Tutoriel-IA-cardiaque#3-collecter-vos-propres-ecg-avec-lad8232).
- Personne dans le groupe n'a de FA : la classe `fa` vient uniquement de PhysioNet.

### IA du pilulier : collecte du groupe
- SEN-MPU6050 collé au fond du pilulier, 50 Hz, 6 axes, enregistrements de 10 s.
- Personnes : ✏️ À compléter. Protocole complet dans le [tutoriel](Tutoriel-IA-pilulier#3-collecter-les-gestes).
- **Pas de jeu de données open source** avec un capteur placé dans un pilulier. Les jeux les plus proches (capteurs portés au poignet ou fixés sur des objets) sont cités dans le tutoriel, pour comparaison.

---

## 7. Scénario et dashboard Node-RED

Fichier `node-red/flow_tinyml_pilulier.json` : **Menu → Importer** puis **Déployer**. Un nouvel onglet « TinyML – Pilulier cardiaque » est ajouté **sans toucher aux onglets de la partie 1**, avec sa page de dashboard **/dashboard/pilulier**.

![Flow Node-RED](images/flow_pilulier.png)

### États du scénario (nœud « Scénario de traitement »)

| État | Comment on y arrive | Ce qui se passe |
|---|---|---|
| SURVEILLANCE | au démarrage, après une alarme acquittée ou à la fin du suivi | rien |
| PRISE RECOMMANDÉE | `fa` ≥ 80 % sur 2 résultats de suite (vote) | rappel : LED verte + bip. Consigne et compte à rebours sur le dashboard. Notification « INFO » au médecin |
| SUIVI | geste `prise` ≥ 80 % sur 2 fenêtres de suite pendant le délai | rappel arrêté, prise notée dans l'historique, rythme surveillé pendant la durée du suivi |
| ALARME | pilule non prise dans le délai · 2e prise pendant le suivi · pilulier tombé · FA encore présente à la fin du suivi | LED rouge + buzzer rapides, popup, notification « URGENT » ou « IMPORTANT » au médecin |
| (acquittement) | bouton du boîtier ou bouton du dashboard | retour en SURVEILLANCE, pas de nouvelle recommandation pendant la durée du délai |

### Dashboard

| Zone | Contenu |
|---|---|
| Patient | pouls, état des électrodes, **trace ECG en direct** (10 s) |
| IA sur les ESP32 | classe, confiance et temps d'inférence de chaque IA. Message si une IA ne répond plus |
| Traitement | état, consigne au patient, bouton « Acquitter l'alarme » |
| Réglages | seuil FA, nombre de résultats FA de suite, délai pour prendre la pilule, seuil des gestes, durée du suivi |
| Historique | 15 derniers événements |
| Notifications au médecin | 10 dernières notifications (aussi envoyées sur `seb/medecin/notification`) |
| Démo | rejouer une FA réelle, un ECG normal, revenir au capteur |

Des nœuds **TEST** permettent de vérifier tout le scénario sans ESP32 (FA, rythme normal, prise, pilulier tombé).

> ✏️ À compléter : capture du dashboard pendant la démo → `images/dashboard_pilulier.png`

---

## 8. Installation pas à pas

1. **Raspberry** : importer `flow_tinyml_pilulier.json` dans Node-RED, puis Déployer. Ouvrir `http://<IP-Raspberry>:1880/dashboard/pilulier`.
2. **Nœud d'alarme** : téléverser `code/esp32_alarme/esp32_alarme.ino` (WiFi + IP de la Raspberry). Tester avec les boutons TEST du flow.
3. **IA du pilulier** : suivre le [Tutoriel – IA du pilulier](Tutoriel-IA-pilulier) (collecte → Edge Impulse → bibliothèque), puis téléverser `code/esp32_pilulier/esp32_pilulier.ino`.
4. **IA cardiaque** : suivre le [Tutoriel – IA cardiaque](Tutoriel-IA-cardiaque) (script PhysioNet → Edge Impulse → bibliothèque), copier `demo_ecg.h`, puis téléverser `code/esp32_cardiaque/esp32_cardiaque.ino`.
5. Bibliothèques Arduino : **PubSubClient** + la bibliothèque `.zip` de chaque projet Edge Impulse (une par carte).

---

## 9. Résultats et performances sur les cartes

> ✏️ À compléter avec vos chiffres (détails et captures dans chaque tutoriel).

| | IA cardiaque | IA du pilulier |
|---|---|---|
| Précision sur le jeu de test (Edge Impulse) | | |
| Précision sur la carte (essais réels) | | |
| Temps d'inférence sur l'ESP32 (ligne `[IA]`) | ……… ms | ……… ms |
| Flash utilisée (fin de compilation dans l'IDE Arduino) | | |
| RAM, variables globales (fin de compilation) | | |
| RAM libre pendant le fonctionnement (ligne `[PERF]`) | | |

---

## 10. Démonstration de bout en bout

1. Électrodes posées : le dashboard affiche le pouls, la trace ECG et `normal`. Si la personne bouge beaucoup : `bruit`, pas d'alarme.
2. **Démo → « Rejouer une FA réelle »** : le Nœud cardiaque analyse un ECG de FA du jeu de test PhysioNet (jamais vu à l'entraînement). L'IA répond `fa`, la LED verte clignote, le buzzer fait un petit bip, et le dashboard affiche « prenez la pilule prescrite ».
3. On ouvre le pilulier et on prend un bonbon : l'IA du pilulier répond `prise`, la prise est confirmée et le rappel s'arrête.
4. On reprend un bonbon : alarme « deuxième prise », puis acquittement avec le bouton.
5. On fait tomber le pilulier sur un coussin : alarme « pilulier tombé ».
6. On relance une FA sans prendre la pilule : alarme « pilule non prise » à la fin du délai, et notification URGENT au médecin.
7. Moniteurs série : classe, confiance et temps d'inférence de chaque IA.

---

## 11. Correspondance avec les consignes

| Consigne | Où |
|---|---|
| Données réelles, source citée ou protocole décrit | section 6 et tutoriels (PhysioNet 2017 cité, licence ; protocoles de collecte) |
| Au moins 3 classes dont une normale, séparation ~80/20 | `normal`/`fa`/`bruit` ; `repos`/`prise`/`transport`/`chute` ; séparation 80/20 dans les deux projets |
| Chaîne complète fenêtre → traitement du signal → classifieur | section 5 et tutoriels |
| Précision + matrice de confusion commentées | tutoriels, sections « Évaluation » |
| Inférence en temps réel sur la carte, Serial (classe, confiance, temps) | lignes `[IA]` des deux nœuds |
| Résultat en JSON par MQTT | `seb/coeur/resultat`, `seb/pilulier/resultat` |
| Nouvel onglet Node-RED, classe + confiance + historique | onglet « TinyML – Pilulier cardiaque » |
| Alarme au-dessus d'un seuil, visible sur le dashboard et la LED, acquittée par le bouton | section 7 |
| Schéma d'architecture avec le bloc TinyML et les topics | section 3 |
| Performances sur la carte (temps, RAM, Flash) | section 9 |
| Bonus : détection d'anomalie | K-means dans l'IA du pilulier |
| Bonus : données ou personne jamais vues | jeu de test PhysioNet + essais par une personne hors du groupe |
| Bonus : vote sur plusieurs fenêtres | 2 résultats FA et 2 fenêtres de geste de suite, réglables |
| Bonus : combiner plusieurs capteurs | ECG + mouvements du pilulier dans le même scénario |

---

## 12. Limites du système

- **Pas un dispositif médical** : l'AD8232 n'est pas un ECG certifié. Le modèle peut manquer une FA ou en voir une à tort.
- **FA jamais vue en vrai** : la classe `fa` n'a jamais été testée sur un vrai patient porteur de l'AD8232, seulement sur des ECG PhysioNet (enregistrés avec un autre appareil).
- **Confusions possibles** : des extrasystoles fréquentes ou un signal bruité rendent aussi les intervalles R-R irréguliers. C'est pour ça qu'il y a la classe `bruit`, le vote et le seuil.
- **Électrodes** : le patient doit les porter en continu, ce qui n'est pas réaliste au quotidien (une montre ECG serait plus adaptée).
- **Le pilulier vérifie un geste, pas l'ingestion** : la personne peut sortir la pilule sans l'avaler.
- **Un seul pilulier, une seule position du capteur, peu de personnes** pour les gestes.
- **Délais de démonstration courts** (2 min). En vrai, le délai et la durée du suivi seraient fixés par le médecin.
- **Réseau** : sans WiFi ou sans Raspberry, pas de scénario ni d'alarme. Le broker MQTT n'a ni mot de passe ni chiffrement : c'est acceptable en TP, mais pas pour des données de santé réelles.

---

## 13. Fichiers du dépôt et références

| Fichier | Rôle |
|---|---|
| `code/esp32_cardiaque/` (`.ino`, `detecteur_r.h`, `demo_ecg.h`) | ESP32 n°1 : ECG + détection des pics R + IA FA + MQTT + mode démo |
| `code/esp32_pilulier/esp32_pilulier.ino` | ESP32 n°2 : SEN-MPU6050 + IA des gestes + MQTT |
| `code/esp32_alarme/esp32_alarme.ino` | ESP32 n°3 : LED rouge, LED verte, buzzer, bouton |
| `code/collecte_ecg/` | collecte des ECG du groupe (rr, drr) ou affichage brut pour vérifier le signal |
| `code/collecte_pilulier/` | collecte des gestes (data forwarder ou CSV) |
| `outils/ecg_vers_edgeimpulse.py` | Challenge 2017 → fichiers Edge Impulse + `demo_ecg.h` |
| `node-red/flow_tinyml_pilulier.json` | onglet Node-RED de la partie 2 |

**Références**
- PhysioNet/CinC Challenge 2017 : https://physionet.org/content/challenge-2017/1.0.0/
- Moody G. B., Mark R. G. *A new method for detecting atrial fibrillation using R-R intervals*. Computers in Cardiology, 1983.
- Stratégie « pill-in-the-pocket » à la flécaïnide (exemple de protocole hospitalier, NHS Greater Glasgow & Clyde) : https://rightdecisions.scot.nhs.uk/ggc-clinical-guidelines/cardiovascular-disease/medical-management/flecainide-pill-in-the-pocket-pitp-1185
- SparkFun AD8232 Hookup Guide : https://learn.sparkfun.com/tutorials/ad8232-heart-rate-monitor-hookup-guide
- Edge Impulse, documentation : https://docs.edgeimpulse.com/
