// =====================================================================
//  detecteur_r.h : detection des battements (pics R) dans l'ECG
//
//  Methode inspiree de Pan-Tompkins, en 5 etapes, 1 echantillon a la fois :
//   1. retire la ligne de base (moyenne glissante sur 0,2 s)
//   2. derivee                -> fait ressortir les fronts raides du QRS
//   3. carre                  -> tout devient positif (marche si l'ECG est inverse)
//   4. moyenne sur 0,12 s     -> une "bosse" d'energie par QRS
//   5. seuil adaptatif        -> battement quand l'energie depasse 35 % du
//                                niveau recent (qui baisse de moitie en 1 s) ;
//                                periode refractaire de 0,25 s
//
//  FICHIER IDENTIQUE dans esp32_cardiaque/ et collecte_ecg/, et le script
//  Python (outils/ecg_vers_edgeimpulse.py) fait EXACTEMENT les memes calculs :
//  le modele est entraine sur des intervalles R-R calcules de la meme facon.
// =====================================================================
#pragma once

#include <math.h>

#define DR_MAX_BASE   200    // jusqu'a 1000 Hz
#define DR_MAX_INT    120

class DetecteurR {
 public:

  double rrMs = 0;           // intervalle R-R du dernier battement (0 = premier battement)

  explicit DetecteurR(int fs) : fs_(fs) {
    nbBase_ = (int)(0.20 * fs);
    nbInt_ = (int)(0.12 * fs);
    refractaire_ = (long)(0.25 * fs);
    demarrage_ = (long)(2.0 * fs);
    decroissance_ = pow(0.5, 1.0 / (1.0 * fs));   // le niveau diminue de moitie en 1 s
    reinitialiser();
  }

  void reinitialiser() {
    for (int i = 0; i < DR_MAX_BASE; i++) base_[i] = 0;
    for (int i = 0; i < DR_MAX_INT; i++) integ_[i] = 0;
    iBase_ = iInt_ = 0;
    sommeBase_ = sommeInt_ = 0;
    yPrec_ = 0;
    niveau_ = 0;
    auDessus_ = false;
    n_ = 0;
    dernier_ = -1;
    rrMs = 0;
  }

  // Ajoute un echantillon. Renvoie true si un battement vient d'etre detecte.
  bool ajouter(double x) {

    // 1) ligne de base
    sommeBase_ += x - base_[iBase_];
    base_[iBase_] = x;
    iBase_ = (iBase_ + 1) % nbBase_;
    double y = x - sommeBase_ / nbBase_;

    // 2) derivee  3) carre
    double d = y - yPrec_;
    yPrec_ = y;
    double e = d * d;

    // 4) moyenne glissante de l'energie
    sommeInt_ += e - integ_[iInt_];
    integ_[iInt_] = e;
    iInt_ = (iInt_ + 1) % nbInt_;
    double m = sommeInt_ / nbInt_;

    bool battement = false;
    if (n_ >= demarrage_) {                      // on attend 2 s que les filtres se stabilisent
      // 5) seuil adaptatif
      niveau_ = niveau_ * decroissance_;
      if (m > niveau_) niveau_ = m;
      double seuil = 0.35 * niveau_;
      bool dessus = m > seuil;
      if (dessus && !auDessus_ && (dernier_ < 0 || n_ - dernier_ > refractaire_)) {
        battement = true;
        rrMs = (dernier_ < 0) ? 0 : (n_ - dernier_) * 1000.0 / fs_;
        dernier_ = n_;
      }
      auDessus_ = dessus;
    }
    n_++;
    return battement;
  }

 private:
  int fs_, nbBase_, nbInt_;
  long refractaire_, demarrage_, n_, dernier_;
  double decroissance_, sommeBase_, sommeInt_, yPrec_, niveau_;
  double base_[DR_MAX_BASE], integ_[DR_MAX_INT];
  int iBase_, iInt_;
  bool auDessus_;
};
