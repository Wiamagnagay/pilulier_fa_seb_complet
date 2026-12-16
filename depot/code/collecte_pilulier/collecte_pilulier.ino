// =====================================================================
//  COLLECTE DES GESTES DU PILULIER (a televerser sur le NOEUD PILULIER)
//
//  Lit le SEN-MPU6050 colle dans le pilulier a 50 Hz et envoie 6 valeurs
//  par ligne :  accX,accY,accZ,gyrX,gyrY,gyrZ   (m/s2 et deg/s)
//
//   MODE_CSV 0 : pour "edge-impulse-data-forwarder --frequency 50" (recommande)
//                -> uniquement des nombres, rien d'autre
//   MODE_CSV 1 : sans data forwarder : tapez "r" dans le moniteur serie,
//                10 s s'affichent au format CSV (timestamp + 6 axes), a copier
//                dans un fichier "prise.01.csv" et a importer dans Edge Impulse
//
//  IMPORTANT : esp32_pilulier.ino lit le capteur EXACTEMENT pareil
//  (broches, echelles, unites, ordre des axes, frequence).
//
//  Cablage : VCC -> 3V3, GND -> GND, SCL -> GPIO22, SDA -> GPIO21
// =====================================================================

#include <Wire.h>

#define MODE_CSV       0
#define FREQUENCE_HZ   50
#define DUREE_CSV_MS   10000

#define MPU_SDA   21
#define MPU_SCL   22
#define MPU_ADDR  0x68

#define G_VERS_MS2     9.80665f
#define LSB_PAR_G      4096.0f    // +-8 g
#define LSB_PAR_DEG_S  65.5f      // +-500 deg/s

bool mpuEcrire(uint8_t reg, uint8_t valeur) {
  Wire.beginTransmission(MPU_ADDR);
  Wire.write(reg);
  Wire.write(valeur);
  return Wire.endTransmission() == 0;
}

// Debloque le bus I2C : apres un choc ou un faux contact, le MPU6050 peut rester
// bloque en tenant SDA a 0. Quelques impulsions sur SCL le liberent.
void busI2CReparer() {
  Wire.end();
  pinMode(MPU_SDA, INPUT_PULLUP);
  pinMode(MPU_SCL, OUTPUT_OPEN_DRAIN);
  digitalWrite(MPU_SCL, HIGH);
  for (int i = 0; i < 9 && digitalRead(MPU_SDA) == LOW; i++) {
    digitalWrite(MPU_SCL, LOW);  delayMicroseconds(5);
    digitalWrite(MPU_SCL, HIGH); delayMicroseconds(5);
  }
  Wire.begin(MPU_SDA, MPU_SCL, 400000);
}

bool mpuDemarrer() {
  if (!mpuEcrire(0x6B, 0x01)) return false;
  delay(50);
  mpuEcrire(0x1A, 0x04);     // filtre passe-bas ~21 Hz
  mpuEcrire(0x1B, 0x08);     // gyroscope +-500 deg/s
  mpuEcrire(0x1C, 0x10);     // accelerometre +-8 g
  return true;
}

bool mpuLire(float *v) {
  Wire.beginTransmission(MPU_ADDR);
  Wire.write(0x3B);
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom((uint8_t)MPU_ADDR, (uint8_t)14) != 14) return false;
  uint8_t b[14];
  for (int i = 0; i < 14; i++) b[i] = Wire.read();
  for (int k = 0; k < 3; k++) {
    int16_t a = (int16_t)((b[2 * k] << 8) | b[2 * k + 1]);
    int16_t g = (int16_t)((b[8 + 2 * k] << 8) | b[8 + 2 * k + 1]);
    v[k]     = a / LSB_PAR_G * G_VERS_MS2;
    v[3 + k] = g / LSB_PAR_DEG_S;
  }
  return true;
}

void setup() {
  Serial.begin(115200);
  Wire.begin(MPU_SDA, MPU_SCL, 400000);
  while (!mpuDemarrer()) {
    Serial.println("MPU6050 introuvable : verifier le cablage (SDA 21, SCL 22, 3V3, GND)");
    delay(1000);
    busI2CReparer();
  }
#if MODE_CSV
  Serial.println("MPU6050 OK. Tapez r puis Entree pour enregistrer 10 s.");
#endif
}

void loop() {

  static const uint32_t periode_us = 1000000UL / FREQUENCE_HZ;
  static uint32_t prochain = micros();
  float v[6];

#if MODE_CSV
  if (Serial.available() == 0 || Serial.read() != 'r') return;
  Serial.println("timestamp,accX,accY,accZ,gyrX,gyrY,gyrZ");
  uint32_t debut = millis();
  prochain = micros();
  while (millis() - debut < DUREE_CSV_MS) {
    while ((int32_t)(micros() - prochain) < 0) { }
    prochain += periode_us;
    if (mpuLire(v)) {
      Serial.printf("%lu,%.3f,%.3f,%.3f,%.2f,%.2f,%.2f\n", (unsigned long)(millis() - debut),
                    v[0], v[1], v[2], v[3], v[4], v[5]);
    }
  }
  Serial.println("FIN (copiez les lignes ci-dessus dans un fichier .csv)");
#else
  static int echecs = 0;
  while ((int32_t)(micros() - prochain) < 0) { }
  prochain += periode_us;
  if (mpuLire(v)) {
    echecs = 0;
    Serial.printf("%.3f,%.3f,%.3f,%.2f,%.2f,%.2f\n", v[0], v[1], v[2], v[3], v[4], v[5]);
  }
  else if (++echecs >= 10) {                       // 0,2 s sans reponse : on relance le capteur
    echecs = 0;
    busI2CReparer();
    Serial.println(mpuDemarrer() ? "MPU6050 relance" : "MPU6050 ne repond plus : verifier les fils (SDA 21, SCL 22, 3V3, GND)");
    delay(500);
    prochain = micros();
  }
#endif
}
