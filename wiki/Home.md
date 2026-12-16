# Mini-projet SEB – Maintien à domicile des personnes âgées

- **Cours** : Systèmes Embarqués Biomédicaux – ISIS (INSA), 4e année
- **Thème** : maintien à domicile et autonomie des personnes âgées
- **Équipe** : Wiam Agnagay, Aya Fettah, Lucas Rodriguez

Notre prototype aide une personne âgée qui vit seule, en deux parties :

| Partie | Ce qu'elle fait | Page |
|---|---|---|
| **1. Infrastructure IoT** | Mesure le pouls et la SpO2, les affiche en temps réel sur un dashboard Node-RED et déclenche une alarme (dashboard, LED, buzzer) si le pouls sort de la plage normale. Un ESP32 de diagnostic, relié en I2C, affiche l'état du système. | [Partie 1 – Surveillance cardiaque](Projet-Surveillance-cardiaque) |
| **2. TinyML** | Une IA sur un ESP32 détecte la **fibrillation auriculaire** sur l'ECG (AD8232). Le système recommande alors la pilule prescrite. Une 2e IA, sur l'ESP32 du **pilulier** (SEN-MPU6050), vérifie que la pilule a été prise. Sinon : alarme locale et notification au médecin. | [Partie 2 – TinyML : compte rendu](TinyML-Pilulier-cardiaque) |

![Architecture de la partie TinyML](https://raw.githubusercontent.com/Wiamagnagay/pilulier_fa_seb_complet/main/wiki/images/architecture_pilulier.png)

## Comment lire ce wiki

1. **Comprendre le projet** : cette page, puis le schéma ci-dessus.
2. **Refaire la partie 1** : [Partie 1 – Surveillance cardiaque](Projet-Surveillance-cardiaque).
3. **Partie 2 (TinyML)** : le [compte rendu TinyML](TinyML-Pilulier-cardiaque) (cas d'usage, architecture, données, Edge Impulse, performances, code, limites), puis les deux tutoriels pas à pas pour la refaire :
   - [Tutoriel – IA cardiaque (FA)](Tutoriel-IA-cardiaque) : du jeu de données PhysioNet jusqu'au modèle sur l'ESP32
   - [Tutoriel – IA du pilulier (gestes)](Tutoriel-IA-pilulier) : de la collecte des gestes jusqu'au modèle sur l'ESP32
4. **Revoir les bases** (wiki de la partie 1) : [TP1 – ESP32](https://github.com/Wiamagnagay/iotprojet/wiki/TP1-Configuration-ESP32), [TP2 – MQTT et Node-RED](https://github.com/Wiamagnagay/iotprojet/wiki/TP2-MQTT-et-Node-RED), [TP3 – I2C, FreeRTOS et capteur](https://github.com/Wiamagnagay/iotprojet/wiki/TP3-I2C-FreeRTOS-et-capteur).

## Les ESP32 de la partie 2

| ESP32 | Capteur / actionneurs | IA (Edge Impulse, sur la carte) |
|---|---|---|
| n°1 – **Nœud cardiaque** | ECG SparkFun AD8232 | FA : `normal` / `fa` / `bruit`, à partir des intervalles R-R |
| n°2 – **Nœud pilulier** | SEN-MPU6050 (accéléromètre + gyroscope) | gestes : `repos` / `prise` / `transport` / `chute` |
| n°3 – **Nœud d'alarme** | LED rouge, LED verte, buzzer, bouton | – (obéit à Node-RED) |

## Contenu du dépôt

- **Partie 2** (ce dépôt) : dossier [`depot/`](https://github.com/Wiamagnagay/pilulier_fa_seb_complet/tree/main/depot), et les données ECG préparées dans [`donnees_ecg/`](https://github.com/Wiamagnagay/pilulier_fa_seb_complet/tree/main/donnees_ecg).
- **Partie 1** : dépôt [iotprojet](https://github.com/Wiamagnagay/iotprojet/tree/main/depot) (`esp32_principal`, `esp32_diagnostic`, `esp32_pilotage`, `flow_nodered_seb.json`).

```text
depot/code/
  esp32_cardiaque/     partie 2 : ECG + IA FA (detecteur_r.h, demo_ecg.h)
  esp32_pilulier/      partie 2 : SEN-MPU6050 + IA des gestes
  esp32_alarme/        partie 2 : LED, buzzer, bouton
  collecte_ecg/        collecte des ECG du groupe
  collecte_pilulier/   collecte des gestes du pilulier
  test_ad8232/         test des électrodes et du câblage de l'AD8232
depot/outils/
  ecg_vers_edgeimpulse.py   PhysioNet Challenge 2017 -> Edge Impulse
  enregistrer_gestes.py     gestes du pilulier -> Edge Impulse (sans data forwarder)
depot/node-red/
  flow_tinyml_pilulier.json    partie 2 (onglet TinyML)
```

## Dashboards

| Partie | Adresse |
|---|---|
| Partie 1 | `http://<IP-Raspberry>:1880/dashboard/cardio-seb` |
| Partie 2 | `http://<IP-Raspberry>:1880/dashboard/pilulier` |
