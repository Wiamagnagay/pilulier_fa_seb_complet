# Partie TinyML (pilulier connecté + FA) – où mettre chaque fichier

Ce paquet remplace les paquets précédents (version MPU6050 seul et version caméra).
Si vous aviez déjà ajouté la page « TinyML-Personne-au-sol » ou « TinyML-Detection-de-chute » au wiki, supprimez-la.

## Dépôt GitHub, dossier `depot/`
- `README.md` → remplace l'ancien
- `code/esp32_cardiaque/`, `code/esp32_pilulier/`, `code/esp32_alarme/`, `code/collecte_ecg/`, `code/collecte_pilulier/` → nouveaux dossiers
  (les dossiers de la partie 1 ne changent pas)
- `outils/ecg_vers_edgeimpulse.py` → nouveau
- `node-red/flow_tinyml_pilulier.json` → nouveau, à côté de `flow_nodered_seb.json`
- `images/architecture_pilulier.png` → nouveau

## Wiki GitHub
- `Home.md`, `_Sidebar.md`, `Projet-Surveillance-cardiaque.md` → remplacent les pages actuelles
- `TinyML-Pilulier-cardiaque.md`, `Tutoriel-IA-cardiaque.md`, `Tutoriel-IA-pilulier.md` → nouvelles pages
  (sur GitHub : *New Page*, avec exactement ces titres)
- `images/` → 4 images à ajouter au dossier `images` du wiki

## Ordre de travail conseillé
1. Importer le flow Node-RED et téléverser `esp32_alarme` : tester le scénario avec les boutons TEST.
2. Pendant ce temps, lancer `outils/ecg_vers_edgeimpulse.py` sur PhysioNet (Tutoriel IA cardiaque, étape 2).
3. Collecter les gestes du pilulier (Tutoriel IA du pilulier, étape 3) : c'est le plus long.
4. Entraîner les 2 projets Edge Impulse, téléverser les 2 bibliothèques (une par ESP32).
5. Remplir toutes les zones « ✏️ À compléter » avec VOS résultats et captures.

## Avant de pousser sur GitHub
WiFi en `xxxx`, IP en `192.168.X.X`. Ne jamais publier de vrais mots de passe ni de clé API.
