# Les 3 ESP32 et le flow Node-RED (partie 2)

Cette page explique **ce que fait chaque programme** de la partie 2 et **comment le flow Node-RED orchestre le scénario**. L'entraînement des deux IA est expliqué pas à pas dans le [Tutoriel – IA cardiaque](Tutoriel-IA-cardiaque) (ESP32 n°1) et le [Tutoriel – IA du pilulier](Tutoriel-IA-pilulier) (ESP32 n°2). Le compte rendu (résultats, performances, limites) est sur la page [TinyML – Pilulier cardiaque](TinyML-Pilulier-cardiaque).

![Architecture](https://raw.githubusercontent.com/Wiamagnagay/pilulier_fa_seb_complet/main/wiki/images/architecture_pilulier.png)

| Carte | Capteur / sorties | IA | Programme |
|---|---|---|---|
| **ESP32 n°1 – Nœud cardiaque** | SparkFun AD8232 (ECG) | FA : `normal` / `fa` / `bruit` | `depot/code/esp32_cardiaque/` |
| **ESP32 n°2 – Nœud pilulier** | SEN-MPU6050 (accéléromètre + gyroscope) | gestes : `repos` / `prise` / `transport` / `chute` + anomalies | `depot/code/esp32_pilulier/` |
| **ESP32 n°3 – Nœud d'alarme** | LED rouge, LED verte, buzzer passif, bouton | aucune | `depot/code/esp32_alarme/` |
| **Raspberry Pi** | Mosquitto + Node-RED | aucune (orchestration) | `depot/node-red/flow_tinyml_pilulier.json` |

**Avant de téléverser** un programme : remplir `ssid`, `password` et `mqtt_server` (IP de la Raspberry), installer **PubSubClient** et, pour les cartes n°1 et n°2, la bibliothèque `.zip` exportée par Edge Impulse (**Croquis → Inclure une bibliothèque → Ajouter la bibliothèque .ZIP**). Ne jamais publier le vrai mot de passe WiFi sur GitHub.

---

## ESP32 n°1 – Nœud cardiaque (`esp32_cardiaque.ino`)

![Câblage des capteurs](https://raw.githubusercontent.com/Wiamagnagay/pilulier_fa_seb_complet/main/wiki/images/schema_capteurs.png)

**Câblage** : AD8232 OUTPUT → IO36, LO+ → IO34, LO- → IO35, 3.3V → 3V3, GND → GND. Ce sont des entrées de l'ADC1, la seule qui marche avec le WiFi.

**Fichiers**

| Fichier | Rôle |
|---|---|
| `esp32_cardiaque.ino` | programme principal (FreeRTOS, IA, MQTT) |
| `detecteur_r.h` | détecteur des pics R, identique à celui du script Python qui a préparé les données d'entraînement |
| `demo_ecg.h` | 3 ECG réels du jeu de test PhysioNet (2 FA, 1 normal), créés par `ecg_vers_edgeimpulse.py`, rejoués pendant la démo |

**Tâches FreeRTOS**

| Tâche | Cœur, priorité | Ce qu'elle fait |
|---|---|---|
| `tacheECG` | cœur 1, priorité 3, toutes les 4 ms (250 Hz) | lit l'ECG (ou l'ECG de démo), vérifie les électrodes (LO+/LO-, anti-rebond 0,2 s), garde 1 point sur 5 pour la trace du dashboard, détecte les pics R, calcule `rr` et `drr`. Tous les 2 battements, elle envoie la fenêtre des **20 derniers battements** à la tâche IA (file FreeRTOS) |
| `tacheIA` | cœur 1, priorité 1 | lance `run_classifier()` sur la fenêtre et affiche une ligne `[IA]` (classe, confiance, temps d'inférence, bpm, source, scores) |
| `tacheMQTT` | cœur 0, priorité 1 | WiFi + MQTT. Publie `seb/coeur/resultat` à chaque résultat, `seb/coeur/donnees` toutes les 2 s, `seb/coeur/ecg` toutes les 0,5 s ; écoute `seb/coeur/demo` |

**Détecteur des pics R** (type Pan-Tompkins simplifié) : ligne de base retirée (moyenne glissante 0,2 s), dérivée, mise au carré, intégration sur 0,12 s, seuil adaptatif à 35 % d'un niveau qui décroît (demi-vie 1 s), période réfractaire de 0,25 s, 2 s de démarrage. Les intervalles R-R hors de 200 à 2 500 ms sont ignorés.

**Moniteur série (115 200 bauds)**
```
[ECG] Electrodes OK : analyse en cours (20 battements avant le 1er resultat)
[IA] normal (confiance 0.97) | inference … ms | 74 bpm | capteur | …
[ECG] Electrode decollee : analyse en pause (LO+=1, LO-=0)
[PERF] RAM libre … o (minimum … o) | pile libre tacheIA … o | Flash utilisee … o sur … o
```

**Mode démo** : le bouton « Rejouer une FA réelle » du dashboard publie `fa` sur `seb/coeur/demo`. La carte remplace alors l'AD8232 par un ECG réel du jeu de test, échantillon par échantillon à 250 Hz : la détection des pics R et l'IA restent faites sur l'ESP32. `stop` revient au capteur.

**Programmes de test** : `test_ad8232.ino` affiche LO+, LO- et l'ECG 4 fois par seconde (diagnostic des électrodes et du câblage) ; `collecte_ecg.ino` affiche l'ECG brut pour le traceur série (`MODE 0`) ou les `rr,drr` (`MODE 1`).

---

## ESP32 n°2 – Nœud pilulier (`esp32_pilulier.ino`)

**Câblage** : SEN-MPU6050 SDA → IO21, SCL → IO22, VCC → 3V3, GND → GND (adresse 0x68). Le capteur est collé au fond du pilulier, toujours dans le même sens.

**Réglages du MPU6050** (registres, sans bibliothèque) : accéléromètre ±8 g (4 096 LSB/g), gyroscope ±500 °/s (65,5 LSB/°/s), filtre passe-bas ≈ 21 Hz, 6 axes convertis en m/s² et °/s. Ce sont exactement les réglages de `collecte_pilulier.ino`, avec lequel les données d'entraînement ont été enregistrées.

**Tâches FreeRTOS**

| Tâche | Cœur, priorité | Ce qu'elle fait |
|---|---|---|
| `tacheMPU` | cœur 1, priorité 3, toutes les 20 ms (50 Hz) | lit les 6 axes et les range dans un tampon circulaire de 2 s (100 × 6 valeurs). Si le capteur ne répond plus (choc, fil desserré), elle **débloque le bus I2C** et relance le capteur toutes les secondes |
| `tacheIA` | cœur 1, priorité 1, toutes les 500 ms | copie les 2 dernières secondes, lance `run_classifier()` (Spectral Analysis + réseau + K-means), affiche une ligne `[IA]` |
| `tacheMQTT` | cœur 0, priorité 1 | publie `seb/pilulier/resultat` à chaque résultat |

**Moniteur série** (mesuré sur notre carte) :

![Moniteur série du Nœud pilulier](https://raw.githubusercontent.com/Wiamagnagay/pilulier_fa_seb_complet/main/wiki/images/ia_pilulier_serial.png)

**Programme de collecte** : `collecte_pilulier.ino` envoie les 6 axes à 50 Hz sur le port série (`MODE_CSV 0`), lus par `outils/enregistrer_gestes.py`. Lui aussi relance le capteur si le bus I2C se bloque.

---

## ESP32 n°3 – Nœud d'alarme (`esp32_alarme.ino`)

![Câblage du Nœud d'alarme](https://raw.githubusercontent.com/Wiamagnagay/pilulier_fa_seb_complet/main/wiki/images/schema_alarme.png)

**Câblage** (même montage que le pilotage de la partie 1) : LED rouge IO25 + 220 Ω, LED verte IO27 + 220 Ω, buzzer passif IO23, bouton IO26 → GND (résistance de tirage interne). Ce nœud ne décide rien : il obéit à Node-RED.

| Topic | Sens | Effet |
|---|---|---|
| `seb/pilotage/mode` | reçu | `OFF` / `RAPPEL` / `ALARME` |
| `seb/led_verte/cmd` | reçu | `ON` / `OFF` : LED verte = rythme cardiaque normal |
| `seb/alarme/cmd`, `seb/led/cmd` | reçus | commandes de la partie 1 (toujours gérées) |
| `seb/bouton` | envoyé | `appuye` / `relache` : acquitte les alarmes |

**Sorties, par ordre de priorité**

| Situation | LED rouge | Buzzer |
|---|---|---|
| ALARME (TinyML) | clignote toutes les 125 ms | **sirène** : le son monte de 1 200 à 2 800 Hz puis redescend, en 0,6 s |
| alarme cardiaque de la partie 1 | clignote toutes les 250 ms | « pin-pon » à 2 tons (2 000 / 1 400 Hz) |
| RAPPEL | clignote toutes les 500 ms | « ding-dong » (1 568 puis 1 319 Hz) toutes les 3 s |
| normal | bouton LED du dashboard (partie 1) | muet |

La **LED verte** suit uniquement `seb/led_verte/cmd`, quel que soit le mode.

**Buzzer passif** : allumé et éteint comme un interrupteur, il ne fait que des clics (« tic tac »). Le programme lui envoie donc une fréquence avec le PWM de l'ESP32 (`ledcWriteTone`), ce qui marche avec les versions 2 et 3 du support ESP32 de l'IDE Arduino. Pour un buzzer actif : `#define BUZZER_PASSIF 0`.

**Test du montage au démarrage** : LED rouge 1 s, LED verte 1 s, sirène 1 s, avec un message dans le moniteur série. Si les couleurs sont inversées, échanger `LED_ROUGE_PIN` et `LED_VERTE_PIN` en haut du code.

---

## Flow Node-RED (`flow_tinyml_pilulier.json`)

**Installation** : Node-RED → **☰ → Importer** → choisir le fichier → **Importer** → **Déployer**. Il faut le même Node-RED que la partie 1 (la page utilise son dashboard). Si une ancienne version est déjà importée, supprimer d'abord l'onglet **et** ses nœuds de configuration (groupes, page « Pilulier cardiaque », broker « Mosquitto (Raspberry) Pilulier »), sinon des groupes peuvent manquer (« No group configured »).

![Flow Node-RED](https://raw.githubusercontent.com/Wiamagnagay/pilulier_fa_seb_complet/main/wiki/images/flow_pilulier.png)

| Partie du flow | Contenu |
|---|---|
| 1) Patient | `seb/coeur/donnees` → pouls, électrodes ; `seb/coeur/ecg` → trace ECG en direct (10 s) |
| 2) Résultats des IA | `seb/coeur/resultat` et `seb/pilulier/resultat` → affichage (classe, confiance, temps). Chien de garde : message si aucune IA cardiaque depuis 20 s ou aucune IA du pilulier depuis 5 s |
| 3) Scénario | nœud « Scénario de traitement » (machine à états), historique, notifications au médecin (`seb/medecin/notification`), mode envoyé au Nœud d'alarme (`seb/pilotage/mode`, retain) |
| 4) Réglages | 5 curseurs du dashboard, enregistrés dans des variables du flow |
| 5) Démo | 3 boutons qui publient `fa`, `normal` ou `stop` sur `seb/coeur/demo` |
| 6) Tests | boutons TEST qui simulent les deux IA sans ESP32 (5 résultats à 50 ms d'intervalle) |
| 7) LED verte | `ON` seulement si l'IA cardiaque dit `normal` ; `OFF` si FA, bruit, électrodes décollées ou plus de résultat depuis 20 s (`seb/led_verte/cmd`, retain, envoyé seulement quand ça change) |

**Règles du scénario**

| Règle | Valeur par défaut (curseur) |
|---|---|
| Une FA est retenue si | `fa` ≥ **80 %** de confiance sur **2 résultats de suite** |
| Délai pour prendre la pilule | **2 min** |
| Une prise est confirmée si | `prise` ≥ **80 %** sur **2 fenêtres de suite** ; un même geste n'est compté qu'une fois (nouveau geste après 5 s sans fenêtre `prise`) |
| Une chute est retenue si | `chute` ≥ 80 % sur **une** fenêtre (une chute ne dure qu'une fraction de seconde) |
| Surveillance après la prise | **2 min** : si la FA est encore là à la fin → ALARME |
| Après un acquittement | pas de nouvelle recommandation pendant la durée du délai |

**États** : SURVEILLANCE → PRISE RECOMMANDÉE (rappel) → SUIVI (prise confirmée) → retour en SURVEILLANCE. ALARME en cas de pilule non prise, deuxième prise, pilulier tombé ou FA persistante ; l'acquittement (bouton du boîtier ou du dashboard) ramène en SURVEILLANCE.

**Dashboard** : `http://<IP-Raspberry>:1880/dashboard/pilulier` – patient (pouls, électrodes, ECG en direct), IA sur les ESP32, traitement (état, consigne, acquittement), réglages, historique, notifications au médecin, démo.

> ✏️ À compléter : capture du dashboard pendant la démo → `images/dashboard_pilulier.png`

---

## Outils (`depot/outils/`)

| Script | Rôle | Commande |
|---|---|---|
| `ecg_vers_edgeimpulse.py` | PhysioNet Challenge 2017 → fichiers Edge Impulse (`rr`, `drr` par battement) + `demo_ecg.h` + `resume.csv` | `python ecg_vers_edgeimpulse.py --dossier <training2017> --sortie donnees_ecg` |
| `enregistrer_gestes.py` | enregistre les gestes du pilulier depuis le port série (10 s par fichier, label dans le nom), sans Node.js ni droits administrateur | `python enregistrer_gestes.py --port COM5 --label prise --nombre 40` |
