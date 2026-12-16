// =====================================================================
//  COLLECTE ECG AVEC L'AD8232 (a televerser sur le NOEUD CARDIAQUE)
//
//  MODE 0 : verifier le signal -> ECG brut a 250 Hz, a regarder dans le
//           TRACEUR SERIE de l'IDE Arduino (Outils > Traceur serie)
//  MODE 1 : collecter pour Edge Impulse -> 1 ligne par battement : rr,drr
//           (memes calculs que esp32_cardiaque.ino et que le script Python)
//           edge-impulse-data-forwarder --frequency 1
//           (1 valeur par battement : la frequence 1 Hz est "nominale")
//
//  Classes collectees avec NOTRE capteur (pour completer PhysioNet) :
//   normal : assis, calme, electrodes bien collees (plusieurs minutes, plusieurs personnes)
//   bruit  : on bouge les bras, on tire doucement sur les cables, electrode mal collee
//  (la FA vient uniquement de PhysioNet : personne dans le groupe n'en a)
//
//  Cablage : 3.3V -> 3V3, GND -> GND, OUTPUT -> GPIO36, LO+ -> GPIO34, LO- -> GPIO35
//  SECURITE : ordinateur portable SUR BATTERIE pendant qu'on porte les electrodes.
//  Fichier a cote : detecteur_r.h (identique a celui de esp32_cardiaque)
// =====================================================================

#include "detecteur_r.h"

#define MODE         1
#define ECG_PIN      36
#define LO_PLUS_PIN  34
#define LO_MOINS_PIN 35
#define FS           250
#define RR_MIN       200
#define RR_MAX       2500
#define ANTI_REBOND  50       // electrodes : etat stable pendant 0,2 s (comme esp32_cardiaque)

DetecteurR detecteur(FS);
int rrPrecedent = -1;
bool electrodesOK = false;
int rebond = 0;

void setup() {
  Serial.begin(115200);
  pinMode(LO_PLUS_PIN, INPUT);
  pinMode(LO_MOINS_PIN, INPUT);
  analogReadResolution(12);
}

void loop() {

  static uint32_t prochain = micros();
  while ((int32_t)(micros() - prochain) < 0) { }
  prochain += 1000000UL / FS;                      // 4 ms

  // Electrodes, avec anti-rebond de 0,2 s (memes regles que esp32_cardiaque.ino)
  bool ok = digitalRead(LO_PLUS_PIN) == LOW && digitalRead(LO_MOINS_PIN) == LOW;
  if (ok != electrodesOK) {
    if (++rebond >= ANTI_REBOND) {
      rebond = 0;
      electrodesOK = ok;
      detecteur.reinitialiser();                   // on recommence a chaque changement
      rrPrecedent = -1;
    }
  }
  else rebond = 0;
  if (!electrodesOK) return;                       // electrode decollee : rien a envoyer

  int x = analogRead(ECG_PIN);

#if MODE == 0
  Serial.println(x);
#else
  if (detecteur.ajouter(x) && detecteur.rrMs > 0) {
    int rr = (int)lround(fmin(fmax(detecteur.rrMs, RR_MIN), RR_MAX));
    int drr = (rrPrecedent < 0) ? 0 : rr - rrPrecedent;
    rrPrecedent = rr;
    Serial.printf("%d,%d\n", rr, drr);
  }
#endif
}
