# Mini-projet SEB – Maintien à domicile des personnes âgées (ESP32 + MQTT + Node-RED + TinyML)

Prototype de surveillance du **pouls** et de la **SpO2** pour personnes âgées, réalisé dans le cours Systèmes Embarqués Biomédicaux (ISIS).

![Architecture](images/architecture.png)

- **Nœud Principal** (ESP32) : capteur DFRobot Gravity MAX30102 + envoi MQTT + esclave I2C, avec 2 tâches FreeRTOS.
- **Nœud de diagnostic** (ESP32) : maître I2C, affiche l'état du Nœud Principal dans le moniteur série.
- **Nœud de pilotage** (ESP32) : LED d'alarme, LED verte, buzzer et bouton, pilotés via MQTT.
- **Raspberry Pi** : Mosquitto + Node-RED (dashboard, logique d'alarme).

**Partie 2 – TinyML (pilulier connecté + fibrillation auriculaire)** : 1 capteur et 1 IA Edge Impulse par ESP32.
- **Nœud cardiaque** : ECG SparkFun AD8232 → détection des pics R → IA FA (normal / fa / bruit).
- **Nœud pilulier** : SEN-MPU6050 dans le pilulier → IA des gestes (repos / prise / transport / chute).
- **Nœud d'alarme** : LED rouge, LED verte, buzzer, bouton.
- **Node-RED** : FA détectée → prise recommandée → confirmée par le pilulier, sinon alarme + notification au médecin.

![Architecture TinyML](images/architecture_pilulier.png)

📖 **Toute la documentation est dans le [Wiki](../../wiki).**

## Contenu

```text
code/
  esp32_principal/  esp32_diagnostic/  esp32_pilotage/   partie 1
  outils/diagnostic_capteur/                            partie 1 (outil)
  esp32_cardiaque/   esp32_cardiaque.ino + detecteur_r.h + demo_ecg.h   partie 2
  esp32_pilulier/    esp32_pilulier.ino                                 partie 2
  esp32_alarme/      esp32_alarme.ino                                   partie 2
  collecte_ecg/      collecte_ecg.ino + detecteur_r.h
  collecte_pilulier/ collecte_pilulier.ino
  test_ad8232/       test_ad8232.ino (verifier les electrodes et le cablage)
outils/
  ecg_vers_edgeimpulse.py      PhysioNet Challenge 2017 -> Edge Impulse
  enregistrer_gestes.py        gestes du pilulier -> Edge Impulse (sans data forwarder)
node-red/
  flow_nodered_seb.json        partie 1
  flow_tinyml_pilulier.json    partie 2
images/
```

## Démarrage rapide

1. **Raspberry Pi** : installer Mosquitto (avec accès distant), Node-RED et `@flowfuse/node-red-dashboard`. Importer `node-red/flow_nodered_seb.json`, puis **Déployer**.
2. **ESP32** : installer les bibliothèques **PubSubClient**, **DFRobot_BloodOxygen_S** et **DFRobot_RTU**. Renseigner le WiFi et l'IP de la Raspberry dans `esp32_principal.ino` et `esp32_pilotage.ino`, puis téléverser chaque code sur son ESP32.
3. **Dashboard** : `http://<IP-Raspberry>:1880/dashboard/cardio-seb`
4. **Partie 2 (TinyML)** : suivre la page TinyML du wiki et ses deux tutoriels (IA cardiaque, IA du pilulier), importer `node-red/flow_tinyml_pilulier.json`, puis ouvrir `http://<IP-Raspberry>:1880/dashboard/pilulier`.
