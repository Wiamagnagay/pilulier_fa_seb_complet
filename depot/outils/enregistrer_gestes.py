#!/usr/bin/env python3
"""
enregistrer_gestes.py
=====================

Enregistre les gestes du pilulier SANS le data forwarder d'Edge Impulse
(pas besoin de Node.js ni de edge-impulse-cli).

L'ESP32 n°2 doit tourner avec code/collecte_pilulier/collecte_pilulier.ino
en MODE_CSV 0 : il envoie 50 lignes par seconde "accX,accY,accZ,gyrX,gyrY,gyrZ".
Le script lit ces lignes sur le port serie et ecrit un fichier par
enregistrement, au format d'acquisition Edge Impulse (le meme que pour l'ECG) :

    <sortie>/<label>.<date>_<numero>.json

Edge Impulse lit le label dans le debut du nom ("Infer from filename").

Preparation :
  1. pip install pyserial
  2. Fermer le moniteur serie de l'Arduino IDE (sinon le port est occupe)
  3. python enregistrer_gestes.py --liste            (pour trouver le port, ex. COM5)

Exemples :
  python enregistrer_gestes.py --port COM5 --label prise --nombre 40
  python enregistrer_gestes.py --port COM5 --label repos --nombre 30 --continu
  python enregistrer_gestes.py --port COM5 --label chute --nombre 40 --sortie gestes_test

Pendant l'enregistrement :
  Entree = enregistrer le suivant   s = supprimer le dernier   q = quitter
  --continu : enregistrements les uns apres les autres, sans appuyer sur Entree
"""

import argparse
import json
import os
import sys
import time

try:
    import serial
    from serial.tools import list_ports
except ImportError:
    sys.exit("Module manquant : lancez   pip install pyserial")

AXES = ["accX", "accY", "accZ", "gyrX", "gyrY", "gyrZ"]
UNITES = ["m/s2", "m/s2", "m/s2", "deg/s", "deg/s", "deg/s"]
FREQUENCE_HZ = 50                       # comme collecte_pilulier.ino et esp32_pilulier.ino


def lister_ports():
    ports = list(list_ports.comports())
    if not ports:
        print("Aucun port serie trouve. L'ESP32 est-il branche ?")
    for p in ports:
        print(f"  {p.device:10s} {p.description}")


def lire_ligne(port):
    """Renvoie les 6 valeurs d'une ligne, ou None si la ligne n'est pas une mesure."""
    brut = port.readline().decode("ascii", errors="ignore").strip()
    if not brut:
        return None, ""
    morceaux = brut.split(",")
    if len(morceaux) != 6:
        return None, brut
    try:
        return [float(m) for m in morceaux], brut
    except ValueError:
        return None, brut


class Connexion:
    """Port serie de l'ESP32, qui se rouvre tout seul si le cable USB est debranche."""

    def __init__(self, nom, baud):
        self.nom, self.baud, self.port = nom, baud, None
        try:
            self.port = serial.Serial(nom, baud, timeout=1)
        except serial.SerialException as e:
            sys.exit(f"Impossible d'ouvrir {nom} : {e}\n"
                     "-> moniteur serie de l'Arduino IDE encore ouvert ? mauvais port ? (--liste)")
        self.attendre_demarrage()

    def attendre_demarrage(self):
        print(f"Connexion a {self.nom}... (l'ESP32 redemarre, attente 3 s)")
        time.sleep(3)
        self.port.reset_input_buffer()

    def reconnecter(self):
        try:
            self.port.close()
        except Exception:
            pass
        print(f"  Connexion perdue : rebranchez l'ESP32 sur {self.nom} (Ctrl+C pour quitter)...")
        while True:
            time.sleep(1)
            try:
                self.port = serial.Serial(self.nom, self.baud, timeout=1)
                break
            except serial.SerialException:
                pass
        self.attendre_demarrage()

    def fermer(self):
        try:
            self.port.close()
        except Exception:
            pass


def enregistrer(conn, nb_mesures):
    """Lit exactement nb_mesures lignes valides (la cadence vient de l'ESP32 : 50 Hz).
    Renvoie None si les mesures s'arretent (fil du MPU6050 arrache, cable USB debranche...)."""
    try:
        conn.port.reset_input_buffer()
        conn.port.readline()                         # ligne peut-etre coupee : on la jette
        valeurs, derniere = [], time.time()
        while len(valeurs) < nb_mesures:
            v, brut = lire_ligne(conn.port)
            if v is not None:
                valeurs.append(v)
                derniere = time.time()
            elif brut:                               # message du capteur = incident
                print(f"  [ESP32] {brut}")
                return None                          # mesures avec un trou : on ne garde pas
            if time.time() - derniere > 2:           # plus rien depuis 2 s
                print("  Plus aucune mesure depuis 2 s : fil du MPU6050 decroche ?"
                      " (ou collecte_pilulier.ino pas en MODE_CSV 0)")
                return None
        return valeurs
    except (serial.SerialException, OSError):
        conn.reconnecter()
        return None


def ecrire_json_ei(chemin, valeurs):
    donnees = {
        "protected": {"ver": "v1", "alg": "none", "iat": int(time.time())},
        "signature": "0" * 64,
        "payload": {
            "device_name": "ESP32_pilulier",
            "device_type": "SEN-MPU6050_ESP32",
            "interval_ms": 1000 // FREQUENCE_HZ,      # 20 ms
            "sensors": [{"name": n, "units": u} for n, u in zip(AXES, UNITES)],
            "values": [[round(x, 3) for x in v] for v in valeurs],
        },
    }
    with open(chemin, "w") as f:
        json.dump(donnees, f)


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--port", help="port serie de l'ESP32 n°2 (ex. COM5 ou /dev/ttyUSB0)")
    p.add_argument("--label", help="repos, prise, transport ou chute")
    p.add_argument("--nombre", type=int, default=10, help="nombre d'enregistrements (defaut 10)")
    p.add_argument("--duree", type=float, default=10, help="duree d'un enregistrement en s (defaut 10)")
    p.add_argument("--sortie", default="gestes_pilulier", help="dossier des fichiers (defaut gestes_pilulier)")
    p.add_argument("--continu", action="store_true", help="sans appuyer sur Entree entre deux enregistrements")
    p.add_argument("--liste", action="store_true", help="afficher les ports serie et quitter")
    p.add_argument("--baud", type=int, default=115200)
    a = p.parse_args()

    if a.liste or not a.port or not a.label:
        if not a.liste:
            print("Il faut --port et --label. Ports disponibles :")
        lister_ports()
        return
    if "." in a.label or " " in a.label:
        sys.exit("Le label ne doit contenir ni point ni espace (ex. prise)")

    os.makedirs(a.sortie, exist_ok=True)
    nb_mesures = int(round(a.duree * FREQUENCE_HZ))
    session = time.strftime("%Y%m%d-%H%M%S")

    conn = Connexion(a.port, a.baud)
    if enregistrer(conn, 10) is None:                # test : on recoit bien des mesures ?
        conn.fermer()
        return
    print("Mesures recues : OK\n")

    fichiers, k, demander = [], 0, True
    while k < a.nombre:
        if not a.continu or demander:
            demander = False
            choix = input(f"[{a.label}] enregistrement {k + 1}/{a.nombre} - Entree pour demarrer"
                          f"{', s = supprimer le dernier' if fichiers else ''}, q = quitter : ").strip().lower()
            if choix == "q":
                break
            if choix == "s":
                if fichiers:
                    os.remove(fichiers.pop())
                    k -= 1
                    print("  Dernier enregistrement supprime.")
                continue
        print(f"  >>> GO ({a.duree:g} s)")
        valeurs = enregistrer(conn, nb_mesures)
        if valeurs is None:
            print("  Cet enregistrement n'est PAS sauvegarde. Revissez/rebranchez les fils du MPU6050,"
                  " ou debranchez puis rebranchez le cable USB,")
            print("  puis appuyez sur Entree pour le recommencer.")
            demander = True
            continue
        chemin = os.path.join(a.sortie, f"{a.label}.{session}_{k + 1:02d}.json")
        ecrire_json_ei(chemin, valeurs)
        fichiers.append(chemin)
        k += 1
        print(f"  <<< STOP : {chemin}")

    conn.fermer()
    print(f"\n{len(fichiers)} fichier(s) '{a.label}' dans {a.sortie}/")
    print("Edge Impulse : Data acquisition > Add data > Upload data > Select a folder,"
          " label 'Infer from filename'")


if __name__ == "__main__":
    try:
        main()
    except KeyboardInterrupt:
        print("\nArrete.")
