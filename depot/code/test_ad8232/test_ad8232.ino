// =====================================================================
//  TEST DU CAPTEUR AD8232 (a televerser seul, sans WiFi ni IA)
//
//  Affiche 4 fois par seconde l'etat des broches LO+ / LO- et la valeur ECG.
//  Moniteur serie a 115200 bauds.
//
//   LO+ = 0 et LO- = 0  -> electrodes OK
//   LO+ = 1             -> l'AD8232 voit l'electrode "+" decollee
//   LO- = 1             -> l'AD8232 voit l'electrode "-" decollee
//   valeurs qui changent sans arret (0, 1, 0, 1...) alors que personne ne bouge
//                       -> fil LO+ ou LO- mal branche (GPIO34/35 "en l'air")
//   ECG toujours a 0 ou a 4095 -> fil OUTPUT ou alimentation a verifier
//
//  Cablage (le meme que esp32_cardiaque) :
//   3.3V -> 3V3   GND -> GND   OUTPUT -> GPIO36   LO+ -> GPIO34   LO- -> GPIO35
//  SECURITE : ordinateur portable SUR BATTERIE pendant qu'on porte les electrodes.
// =====================================================================

#define ECG_PIN      36
#define LO_PLUS_PIN  34
#define LO_MOINS_PIN 35

void setup() {
  Serial.begin(115200);
  pinMode(LO_PLUS_PIN, INPUT);
  pinMode(LO_MOINS_PIN, INPUT);
  analogReadResolution(12);
  delay(500);
  Serial.println("\n=== Test AD8232 ===");
}

void loop() {
  int loPlus  = digitalRead(LO_PLUS_PIN);
  int loMoins = digitalRead(LO_MOINS_PIN);
  int ecg     = analogRead(ECG_PIN);

  const char *etat;
  if (loPlus == LOW && loMoins == LOW) etat = "electrodes OK";
  else if (loPlus == HIGH && loMoins == HIGH) etat = "les deux cotes decolles";
  else if (loPlus == HIGH) etat = "electrode + decollee";
  else etat = "electrode - decollee";

  Serial.printf("LO+ = %d | LO- = %d | ECG = %4d | %s\n", loPlus, loMoins, ecg, etat);
  delay(250);
}
