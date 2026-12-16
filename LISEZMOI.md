# Mini-projet SEB – Partie 2 : TinyML (pilulier connecté + fibrillation auriculaire)

Équipe : Wiam Agnagay, Aya Fettah, Lucas Rodriguez – ISIS (INSA), Systèmes Embarqués Biomédicaux.

**Compte rendu complet : voir le Wiki du dépôt** (page « TinyML-Pilulier-cardiaque »).

| Dossier | Contenu |
|---|---|
| `depot/code/` | programmes des 3 ESP32 (`esp32_cardiaque`, `esp32_pilulier`, `esp32_alarme`) + collecte et tests des capteurs |
| `depot/outils/` | `ecg_vers_edgeimpulse.py` (PhysioNet 2017 → Edge Impulse) et `enregistrer_gestes.py` (gestes du pilulier → Edge Impulse) |
| `depot/node-red/` | `flow_tinyml_pilulier.json` : onglet Node-RED de la partie 2 |
| `donnees_ecg/` | ECG du PhysioNet/CinC Challenge 2017 préparés pour Edge Impulse (licence ODC-By 1.0) |
| `wiki/` | pages et images du wiki |

Les identifiants WiFi et l'adresse du broker sont remplacés par `xxxx` et `192.168.X.X` : chacun les remplit sur son PC avant de téléverser.
