#!/usr/bin/env python3
"""
ecg_vers_edgeimpulse.py
=======================

Prepare le jeu de donnees de l'IA cardiaque a partir du PhysioNet/CinC
Challenge 2017 : 8 528 ECG reels a 1 derivation (comme l'AD8232), de 9 a
61 s, annotes Normal (N), Fibrillation auriculaire (A), Autre rythme (O)
ou Bruite (~). Licence Open Data Commons Attribution v1.0 (a citer).

Pour chaque ECG, le script fait EXACTEMENT ce que fera le Noeud cardiaque :
  1. reechantillonne a 250 Hz (frequence de l'AD8232 sur l'ESP32)
  2. detecte les battements avec le meme detecteur (classe DetecteurR,
     copie ligne a ligne de code/esp32_cardiaque/detecteur_r.h)
  3. calcule pour chaque battement :
        rr  : intervalle R-R en ms
        drr : rr - rr du battement precedent (en ms)
La FA se reconnait a ses intervalles R-R "irregulierement irreguliers".

Classes : normal (N), fa (A), bruit (~)  [+ autre (O) avec --avec-autre]
Separation entrainement / test : 80 / 20, par enregistrement, tiree au hasard.

Fichiers produits (format d'acquisition Edge Impulse, classe = debut du nom) :
  <sortie>/training/<classe>.<enregistrement>.json
  <sortie>/testing/<classe>.<enregistrement>.json
  <sortie>/demo_ecg.h   : 3 ECG REELS du jeu de test (2 FA, 1 normal) a copier
                          dans code/esp32_cardiaque/ pour le mode demonstration
  <sortie>/resume.csv

Preparation :
  1. Telecharger training2017.zip depuis https://physionet.org/content/challenge-2017/1.0.0/
     et le dezipper (dossier "training2017" avec les fichiers .hea, .mat et REFERENCE.csv)
  2. pip install wfdb numpy scipy
  3. python ecg_vers_edgeimpulse.py --dossier training2017 --sortie donnees_ecg
"""

import argparse
import csv
import json
import math
import os
import random

import numpy as np

FS = 250                      # frequence d'echantillonnage de l'AD8232 sur l'ESP32
RR_MIN, RR_MAX = 200, 2500    # bornes des intervalles R-R gardes (ms)
CLASSES = {"N": "normal", "A": "fa", "~": "bruit", "O": "autre"}


class DetecteurR:
    """Meme algorithme, ligne a ligne, que detecteur_r.h sur l'ESP32."""

    def __init__(self, fs):
        self.fs = fs
        self.nb_base = int(0.20 * fs)
        self.nb_int = int(0.12 * fs)
        self.refractaire = int(0.25 * fs)
        self.demarrage = int(2.0 * fs)
        self.decroissance = math.pow(0.5, 1.0 / (1.0 * fs))
        self.base = [0.0] * self.nb_base
        self.integ = [0.0] * self.nb_int
        self.i_base = self.i_int = 0
        self.somme_base = self.somme_int = 0.0
        self.y_prec = 0.0
        self.niveau = 0.0
        self.au_dessus = False
        self.n = 0
        self.dernier = -1
        self.rr_ms = 0.0

    def ajouter(self, x):
        self.somme_base += x - self.base[self.i_base]
        self.base[self.i_base] = x
        self.i_base = (self.i_base + 1) % self.nb_base
        y = x - self.somme_base / self.nb_base

        d = y - self.y_prec
        self.y_prec = y
        e = d * d

        self.somme_int += e - self.integ[self.i_int]
        self.integ[self.i_int] = e
        self.i_int = (self.i_int + 1) % self.nb_int
        m = self.somme_int / self.nb_int

        battement = False
        if self.n >= self.demarrage:
            self.niveau = self.niveau * self.decroissance
            if m > self.niveau:
                self.niveau = m
            seuil = 0.35 * self.niveau
            dessus = m > seuil
            if dessus and not self.au_dessus and (self.dernier < 0 or self.n - self.dernier > self.refractaire):
                battement = True
                self.rr_ms = 0.0 if self.dernier < 0 else (self.n - self.dernier) * 1000.0 / self.fs
                self.dernier = self.n
            self.au_dessus = dessus
        self.n += 1
        return battement


def intervalles_rr(ecg, fs=FS):
    """Liste de (rr, drr) en ms, comme sur l'ESP32."""
    det = DetecteurR(fs)
    valeurs, rr_prec = [], None
    for x in ecg:
        if det.ajouter(float(x)) and det.rr_ms > 0:
            rr = int(round(min(max(det.rr_ms, RR_MIN), RR_MAX)))
            drr = 0 if rr_prec is None else rr - rr_prec
            valeurs.append([rr, drr])
            rr_prec = rr
    return valeurs


def lire_ecg(dossier, nom):
    import wfdb
    from scipy.signal import resample_poly
    rec = wfdb.rdrecord(os.path.join(dossier, nom))
    ecg = rec.p_signal[:, 0]                              # en mV
    fs = int(rec.fs)                                      # 300 Hz
    g = math.gcd(FS, fs)
    return resample_poly(ecg, FS // g, fs // g)           # -> 250 Hz


def ecrire_json_ei(chemin, valeurs):
    donnees = {
        "protected": {"ver": "v1", "alg": "none", "iat": 0},
        "signature": "0" * 64,
        "payload": {
            "device_name": "physionet_challenge2017",
            "device_type": "AD8232_ESP32",
            "interval_ms": 1000,                          # 1 valeur par battement (frequence nominale)
            "sensors": [{"name": "rr", "units": "ms"}, {"name": "drr", "units": "ms"}],
            "values": valeurs,
        },
    }
    with open(chemin, "w") as f:
        json.dump(donnees, f)


def ecrire_demo_h(chemin, clips):
    """Ecrit les ECG de demonstration (jeu de test) en microvolts, a 250 Hz."""
    lignes = ["// Fichier genere par outils/ecg_vers_edgeimpulse.py",
              "// ECG REELS du jeu de TEST du PhysioNet/CinC Challenge 2017 (ODC-By 1.0),",
              "// reechantillonnes a 250 Hz, en microvolts. Jamais utilises pour l'entrainement.",
              "#pragma once", "#include <stdint.h>", "#define DEMO_DISPONIBLE 1",
              f"#define DEMO_NB {len(clips)}", ""]
    for i, (classe, nom, ecg) in enumerate(clips):
        uv = np.clip(np.round(ecg * 1000), -32768, 32767).astype(int)
        lignes.append(f"// demo {i} : {classe} (enregistrement {nom})")
        lignes.append(f"const int16_t DEMO_{i}[{len(uv)}] = {{")
        for k in range(0, len(uv), 20):
            lignes.append("  " + ", ".join(str(v) for v in uv[k:k + 20]) + ",")
        lignes.append("};")
    lignes.append("const int16_t *const DEMO_ECG[DEMO_NB] = { " + ", ".join(f"DEMO_{i}" for i in range(len(clips))) + " };")
    lignes.append("const uint32_t DEMO_TAILLE[DEMO_NB] = { " + ", ".join(str(len(c[2])) for c in clips) + " };")
    lignes.append("const char *const DEMO_CLASSE[DEMO_NB] = { " + ", ".join(f'"{c[0]}"' for c in clips) + " };")
    with open(chemin, "w") as f:
        f.write("\n".join(lignes) + "\n")


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--dossier", default="training2017", help="dossier dezippe du Challenge 2017")
    p.add_argument("--sortie", default="donnees_ecg")
    p.add_argument("--avec-autre", action="store_true", help="garder la classe 'autre' (autres rythmes)")
    p.add_argument("--max-normal", type=int, default=1500, help="nombre max d'ECG normaux (equilibrage)")
    p.add_argument("--min-battements", type=int, default=20, help="taille de la fenetre du modele")
    p.add_argument("--graine", type=int, default=42)
    a = p.parse_args()

    with open(os.path.join(a.dossier, "REFERENCE.csv")) as f:
        reference = [(ligne[0], ligne[1]) for ligne in csv.reader(f) if len(ligne) >= 2]

    random.seed(a.graine)
    random.shuffle(reference)
    normaux = 0
    for dossier in ("training", "testing"):
        os.makedirs(os.path.join(a.sortie, dossier), exist_ok=True)

    resume, clips = {}, []
    for k, (nom, code) in enumerate(reference):
        classe = CLASSES.get(code)
        if classe is None or (classe == "autre" and not a.avec_autre):
            continue
        if classe == "normal":
            if normaux >= a.max_normal:
                continue
            normaux += 1
        ecg = lire_ecg(a.dossier, nom)
        valeurs = intervalles_rr(ecg)
        if len(valeurs) < a.min_battements:
            continue                                      # ECG trop court pour une fenetre
        categorie = "testing" if random.random() < 0.2 else "training"
        ecrire_json_ei(os.path.join(a.sortie, categorie, f"{classe}.{nom}.json"), valeurs)
        resume[(categorie, classe)] = resume.get((categorie, classe), 0) + 1
        # 2 FA et 1 normal du JEU DE TEST pour le mode demonstration (30 s)
        if categorie == "testing" and len(ecg) >= 30 * FS:
            nb = sum(1 for c in clips if c[0] == classe)
            if (classe == "fa" and nb < 2) or (classe == "normal" and nb < 1):
                clips.append((classe, nom, ecg[:30 * FS]))
        if k % 500 == 0:
            print(f"  {k} / {len(reference)} ECG traites")

    if clips:
        ecrire_demo_h(os.path.join(a.sortie, "demo_ecg.h"), clips)
    with open(os.path.join(a.sortie, "resume.csv"), "w", newline="") as f:
        w = csv.writer(f)
        w.writerow(["categorie", "classe", "ecg"])
        for (cat, classe), nb in sorted(resume.items()):
            w.writerow([cat, classe, nb])

    print("\nResume :")
    for (cat, classe), nb in sorted(resume.items()):
        print(f"  {cat:9s} {classe:8s} {nb:5d} ECG")
    print(f"\nA importer dans Edge Impulse : {a.sortie}/training (Training) et {a.sortie}/testing (Testing)")
    print(f"Mode demo : copier {a.sortie}/demo_ecg.h dans code/esp32_cardiaque/")


if __name__ == "__main__":
    main()
