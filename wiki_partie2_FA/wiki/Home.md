# Pilulier connecté et fibrillation auriculaire – Mini-projet SEB, partie 2 (TinyML)

**Systèmes Embarqués Biomédicaux – ISIS (INSA)** · Équipe : Wiam Agnagay, Aya Fettah, Lucas Rodriguez
**Thème : maintien à domicile et autonomie des personnes âgées.**

Le patient porte un ECG (SparkFun AD8232). Une **IA sur l'ESP32 du Nœud cardiaque** détecte la **fibrillation auriculaire (FA)**. Le système recommande alors la **pilule de secours** prescrite par le cardiologue. Une **deuxième IA, sur l'ESP32 du pilulier** (SEN-MPU6050), vérifie que la pilule a bien été prise. Sinon, une **alarme** se déclenche (LED rouge et sirène) et le **médecin est notifié**.

![Architecture](images/architecture_pilulier.png)

## Le montage

<img src="images/photo_montage_tinyml.jpg" alt="Montage complet : Nœud cardiaque, Nœud pilulier et Nœud d'alarme" width="800">

*De gauche à droite : Nœud cardiaque (ESP32 n°1 + AD8232 et ses 3 électrodes), Nœud pilulier (ESP32 n°2 + SEN-MPU6050), Nœud d'alarme (ESP32 n°3 : LED rouge, LED verte, buzzer, bouton).*

## Les pages du wiki

| Page | Contenu |
|---|---|
| **[TinyML – Pilulier cardiaque](TinyML-Pilulier-cardiaque)** | **le compte rendu** : cas d'usage, architecture et topics MQTT, origine des données, captures Edge Impulse, performances sur les cartes, code et flow, limites |
| [Tutoriel – IA cardiaque](Tutoriel-IA-cardiaque) | entraînement de l'**ESP32 n°1** pas à pas : PhysioNet 2017 → Edge Impulse → ESP32, avec tous les réglages et nos résultats |
| [Tutoriel – IA du pilulier](Tutoriel-IA-pilulier) | entraînement de l'**ESP32 n°2** pas à pas : collecte des gestes → Edge Impulse → ESP32, avec tous les réglages et nos résultats |
| [Les 3 ESP32 et Node-RED](Les-3-ESP32-et-Node-RED) | ce que fait chaque programme (tâches FreeRTOS, topics, sons et LED) et le flow Node-RED (scénario, dashboard, tests) |
| [Journal du projet](Journal-du-projet) | ce que nous avons fait, dans l'ordre, avec les problèmes rencontrés et leurs solutions |

## Résultats en bref

| | IA cardiaque (ESP32 n°1) | IA du pilulier (ESP32 n°2) |
|---|---|---|
| Classes | `normal`, `fa`, `bruit` | `repos`, `prise`, `transport`, `chute` (+ anomalies) |
| Données | PhysioNet 2017 : 1 838 ECG d'entraînement, 456 de test | nos gestes : 21 min, 4 457 fenêtres |
| Précision sur le test | 86,8 % | 94,0 % (93,2 % en int8) |
| Modèle int8 | 1 ms, 1,3 Ko de RAM, 14,1 Ko de flash (estimations) | 14,8 ms mesurées sur la carte ; 3,2 Ko de RAM, 16,4 Ko de flash (estimations) |

## Dépôt

| Dossier | Contenu |
|---|---|
| [`depot/code/`](https://github.com/Wiamagnagay/pilulier_fa_seb_complet/tree/main/depot/code) | `esp32_cardiaque`, `esp32_pilulier`, `esp32_alarme`, programmes de collecte et de test |
| [`depot/outils/`](https://github.com/Wiamagnagay/pilulier_fa_seb_complet/tree/main/depot/outils) | `ecg_vers_edgeimpulse.py`, `enregistrer_gestes.py` |
| [`depot/node-red/`](https://github.com/Wiamagnagay/pilulier_fa_seb_complet/tree/main/depot/node-red) | `flow_tinyml_pilulier.json` |
| [`donnees_ecg/`](https://github.com/Wiamagnagay/pilulier_fa_seb_complet/tree/main/donnees_ecg) | ECG PhysioNet préparés pour Edge Impulse |

Partie 1 (infrastructure IoT, TP1 à TP3) : [wiki du dépôt iotprojet](https://github.com/Wiamagnagay/iotprojet/wiki).

> ⚠️ Projet pédagogique : le système ne pose pas de diagnostic et ne choisit pas de traitement.
