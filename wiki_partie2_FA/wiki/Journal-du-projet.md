# Journal du projet – partie 2 (TinyML)

Ce journal retrace ce que nous avons fait pour la partie 2, dans l'ordre : les choix, les entraînements, les essais sur les cartes, les problèmes rencontrés et la façon dont nous les avons résolus.

---

## 1. Choix du sujet (8 décembre)

1. **Point de départ** : un pilulier connecté pour le maintien à domicile. Pour aller au-delà d'un simple rappel, nous avons ajouté une IA : un accéléromètre + gyroscope (SEN-MPU6050) **dans le pilulier** reconnaît les gestes (prise, transport, chute, repos).
2. **Idée finale** : relier le pilulier à une **maladie détectable sur l'ECG**. Nous avons retenu la **fibrillation auriculaire (FA) paroxystique**, parce qu'elle se voit sur une seule dérivation (intervalles R-R irréguliers) et qu'elle peut se traiter par une **« pilule de secours »** (flécaïnide), prise seulement au début d'une crise, sur prescription du cardiologue.
3. **Scénario** : l'ECG détecte la FA → le système recommande la pilule → le pilulier confirme la prise → sinon alarme locale (LED + buzzer) et notification au médecin.
4. **Matériel** : SparkFun **AD8232** pour l'ECG, **SEN-MPU6050** pour le pilulier.
5. **Architecture** : un modèle Edge Impulse par ESP32, et **chaque capteur sur son propre ESP32 avec son IA**. D'où 3 ESP32 : Nœud cardiaque, Nœud pilulier, Nœud d'alarme (qui reprend le Nœud de pilotage de la partie 1).

---

## 2. IA cardiaque – ESP32 n°1 (10 décembre)

Tutoriel complet : [Tutoriel – IA cardiaque](Tutoriel-IA-cardiaque).

**Données.** Le groupe n'a pas d'ECG de FA : nous avons utilisé le **PhysioNet/CinC Challenge 2017** (8 528 ECG réels à une dérivation, licence ODC-By).

- Le script `ecg_vers_edgeimpulse.py` rééchantillonne les ECG à 250 Hz, détecte les pics R **avec le même détecteur que l'ESP32**, et écrit pour chaque battement `rr` et `drr`.
- Résultat : **1 838 ECG d'entraînement et 456 de test** (normal / fa / bruit).
- *Problème rencontré* : `FileNotFoundError … REFERENCE.csv`. Nous avions laissé l'exemple `chemin/vers/training2017` dans la commande. *Solution* : donner le vrai chemin du dossier qui contient les fichiers `.hea`.

**Entraînement Edge Impulse** (projet `ecg_fa_seb`) : fenêtre de 20 battements, bloc Flatten, réseau 20 → 10 neurones, 100 époques.

| | Résultat |
|---|---|
| Validation (int8) | **88,8 %**, perte 0,37 |
| Test sur 456 ECG jamais vus (float32) | **86,79 %** |
| FA reconnue (test) | 84,9 % des fenêtres ; seulement 2,9 % prises pour un rythme normal |
| Fausses FA (test) | 1,7 % des fenêtres normales |
| Modèle int8 (estimation) | 1 ms, 1,3 Ko de RAM, 14,1 Ko de flash |

**Premier essai sur la carte.** Le moniteur série affichait `Electrodes OK`, puis `Electrode decollee : analyse en pause`. Nous avons fait deux corrections :
- un programme de test `test_ad8232.ino`, qui affiche LO+, LO- et l'ECG pour savoir si le problème vient des électrodes ou du câblage ;
- un **anti-rebond de 0,2 s** sur les broches LO+/LO-. Avant, un faux contact d'une fraction de seconde faisait tout recommencer, et l'IA n'arrivait jamais à réunir ses 20 battements.

---

## 3. IA du pilulier – ESP32 n°2 (16 décembre)

Tutoriel complet : [Tutoriel – IA du pilulier](Tutoriel-IA-pilulier).

**Données.** Aucun jeu de données public n'a de capteur **dans un pilulier** : nous avons enregistré nos propres gestes (`repos`, `prise`, `transport`, `chute`), avec des bonbons à la place des pilules et un coussin pour les chutes.

- *Problème* : l'outil d'Edge Impulse (`edge-impulse-cli`, pour le *data forwarder*) ne s'installait pas sur les PC de l'école. Il demandait Visual Studio et des droits administrateur. *Solution* : un script Python, `enregistrer_gestes.py`, qui lit le port série et écrit directement les fichiers au format Edge Impulse (10 s par enregistrement, label dans le nom). Nous avons ajouté le module série à côté du script, pour n'avoir rien à installer.
- *Problème* : après **26 chutes**, l'ESP32 n'envoyait plus de mesures. Un fil s'était desserré, ou le MPU6050 s'était bloqué sur le bus I2C après le choc. *Solution* :
  - les programmes **débloquent le bus I2C et relancent le capteur** tout seuls ;
  - le script ne s'arrête plus : il jette l'enregistrement raté et permet de le recommencer ;
  - il faut attacher les fils au pilulier, pour que la traction ne tire pas sur les broches.
- Total : **21 min de gestes**, soit 4 457 fenêtres de 2 s.

**Entraînement Edge Impulse** (projet `pilulier_seb`) : fenêtre de 2 s à 50 Hz, Spectral Analysis (108 caractéristiques), réseau 20 → 10 neurones, 60 époques, détection d'anomalies K-means.

| | Résultat |
|---|---|
| Validation (float32) | **97,2 %**, perte 0,08 |
| Test (float32) | **94,0 %** ; `repos` 100 %, `transport` 93,9 %, `chute` 90,9 %, `prise` 88,4 % |
| Confusion principale | `prise` → `transport` (9,5 %) |
| int8 contre float32 | 93,22 % contre 94,00 % ; 16,4 Ko contre 20,1 Ko de flash ; 51 contre 52 ms estimés → **int8 choisi** |
| Sur la carte | **14,8 ms par analyse** (traitement du signal 13 ms + réseau 1 ms) |

*Problème* : la version int8 n'apparaissait pas dans Deployment. *Solution* : cocher **Profile int8 model** dans les réglages avancés du classifieur, puis réentraîner.

**Ce que le moniteur série nous a appris.** Lors d'une chute, **une seule** fenêtre est très sûre (`chute` 1,00). Les suivantes mélangent l'impact et le moment où on ramasse le pilulier (0,5 à 0,9). Or Node-RED demandait 2 fenêtres « chute » de suite : la chute n'aurait jamais déclenché l'alarme. *Correction* : une seule fenêtre `chute` à au moins 80 % suffit désormais.

---

## 4. Node-RED et Nœud d'alarme – ESP32 n°3 (16 décembre)

Détail des programmes : [Les 3 ESP32 et Node-RED](Les-3-ESP32-et-Node-RED).

1. **Tests sans ESP32** avec les boutons TEST du flow : FA → rappel, prise → confirmation, deuxième prise, chute, pilule oubliée, FA qui persiste → alarmes, acquittement par le bouton.
2. *Problème* : en ALARME, c'était la **LED verte** qui clignotait. Les deux LED étaient inversées sur la carte (le code n'allume que la broche IO25 en alarme). *Solution* : un **test du montage au démarrage** (LED rouge, LED verte, sirène, avec un message), et les numéros des broches regroupés en haut du code pour les échanger facilement.
3. *Demande du groupe* : la LED verte ne doit s'allumer **que si le rythme est normal**, et toutes les alertes passent sur la LED rouge. *Réalisation* : Node-RED envoie `seb/led_verte/cmd` = `ON` seulement quand l'IA cardiaque répond `normal`. Le rappel et l'alarme utilisent la LED rouge (lente ou rapide).
4. *Problème* : le buzzer faisait « tic tac ». C'est un buzzer **passif**, qui ne fait qu'un clic quand on l'allume comme une LED. *Solution* : l'ESP32 lui envoie une fréquence. Résultat : une **sirène** pour l'alarme et un **ding-dong** pour le rappel.
5. *Problème* : des triangles rouges et des messages « No group configured » après la réimportation du flow : 6 groupes sur 7 du dashboard avaient disparu. *Solution* : supprimer l'onglet et ses nœuds de configuration, puis réimporter le flow dans un Node-RED propre.
6. *Problème* : le bouton « TEST prise » n'arrêtait pas toujours le ding-dong. Le vrai pilulier, posé sur la table, envoyait « repos » toutes les 0,5 s entre les résultats du test, et le compteur des « 2 fenêtres de suite » repartait à zéro. En simulation, 1 clic sur 5 échouait. *Solution* : chaque bouton TEST envoie 5 résultats à 50 ms d'intervalle (aucun échec en simulation).
7. *Amélioration trouvée en analysant ce problème* : pendant une vraie prise, une seule fenêtre mal classée au milieu du geste aurait compté comme une **deuxième prise**, et donc une fausse alarme. Désormais, un nouveau geste n'est compté qu'après **5 s sans fenêtre `prise`**.

---

## 5. Ce qu'il reste à faire

- [ ] Capture de la page **Create impulse** des deux projets Edge Impulse.
- [ ] Temps d'inférence de l'**IA cardiaque** sur la carte (ligne `[IA]`) et lignes `[PERF]` des deux cartes (RAM libre, Flash utilisée).
- [ ] Capture du **dashboard** pendant la démo.
- [x] **Photos du montage** (les 3 nœuds et le montage complet, page [TinyML – Pilulier cardiaque](TinyML-Pilulier-cardiaque#montage-complet)).
- [ ] Précision **int8** de l'IA cardiaque sur le jeu de test (Model testing → Quantized (int8) → Classify all).
- [ ] Répétition de la démonstration complète avec les 3 ESP32 (scénario de la page [TinyML – Pilulier cardiaque](TinyML-Pilulier-cardiaque#c-démonstration-de-bout-en-bout)).
