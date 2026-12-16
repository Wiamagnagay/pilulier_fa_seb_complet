// =====================================================================
//  ESP32 n°2 "NOEUD PILULIER" : SEN-MPU6050 (accelerometre + gyroscope) + IA DES GESTES
//
//  Le module SEN-MPU6050 est colle dans le pilulier. L'IA (Edge Impulse)
//  reconnait le geste fait avec la boite :
//     repos (normal) / prise / transport / chute (critique)
//  -> inference SUR LA CARTE toutes les 0,5 s, fenetre glissante de 2 s, 6 axes a 50 Hz
//
//  MQTT : publie "seb/pilulier/resultat"
//         {"classe":"prise","confiance":0.94,"temps_ms":11.8,"anomalie":0.12}
//
//  FreeRTOS : 3 taches
//   - tacheMPU  (coeur 1, prio 3) : 1 echantillon / 20 ms -> tampon circulaire de 2 s
//   - tacheIA   (coeur 1, prio 1) : inference toutes les 0,5 s
//   - tacheMQTT (coeur 0, prio 1) : WiFi + MQTT
//   La tache d'echantillonnage a la priorite la plus haute : elle interrompt
//   l'inference, donc la frequence reste exactement 50 Hz.
//
//  Cablage SEN-MPU6050 -> ESP32 :
//   VCC -> 3V3   GND -> GND   SCL -> GPIO22   SDA -> GPIO21   (AD0 non branche ou a GND : adresse 0x68)
//
//  Bibliotheques : PubSubClient + bibliotheque Edge Impulse (projet "pilulier_seb")
// =====================================================================

#include <Wire.h>
#include <WiFi.h>
#include <PubSubClient.h>
#include <pilulier_seb_inferencing.h>

// ---------- A MODIFIER ----------
const char *ssid        = "xxxx";
const char *password    = "xxxx";
const char *mqtt_server = "192.168.X.X";   // IP de la Raspberry

#define MQTT_CLIENT_ID  "ESP32_Pilulier_SEB"
#define TOPIC_PILULIER  "seb/pilulier/resultat"

// ---------- MPU6050 : memes reglages que le sketch de collecte ----------
#define MPU_SDA        21
#define MPU_SCL        22
#define MPU_ADDR       0x68
#define G_VERS_MS2     9.80665f
#define LSB_PAR_G      4096.0f    // accelerometre +-8 g
#define LSB_PAR_DEG_S  65.5f      // gyroscope +-500 deg/s

// ---------- IA ----------
#define PAS_INFERENCE_MS 500
#define NB_AXES          EI_CLASSIFIER_RAW_SAMPLES_PER_FRAME   // 6
#define TAILLE_FENETRE   EI_CLASSIFIER_DSP_INPUT_FRAME_SIZE    // 100 x 6 = 600

#if EI_CLASSIFIER_RAW_SAMPLES_PER_FRAME != 6
#error "Le modele du pilulier doit avoir 6 axes : accX, accY, accZ, gyrX, gyrY, gyrZ"
#endif


// =====================================
// DONNEES PARTAGEES
// =====================================

struct Resultat {
  char  classe[24];
  float confiance;
  float dureeMs;
  float anomalie;
};

QueueHandle_t fileResultats;
SemaphoreHandle_t mutexTampon;
TaskHandle_t handleIA = NULL;

float tampon[TAILLE_FENETRE];     // ax,ay,az,gx,gy,gz, ax,... (2 dernieres secondes)
size_t indexEcriture = 0;
uint32_t nbEchantillons = 0;
volatile bool mpuOK = false;

WiFiClient espClient;
PubSubClient client(espClient);


// =====================================
// MPU6050 : lecture directe des registres
// =====================================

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
  if (!mpuEcrire(0x6B, 0x01)) return false;   // reveil, horloge = gyroscope X
  vTaskDelay(pdMS_TO_TICKS(50));
  mpuEcrire(0x1A, 0x04);                       // filtre passe-bas ~21 Hz (anti-repliement a 50 Hz)
  mpuEcrire(0x1B, 0x08);                       // gyroscope +-500 deg/s
  mpuEcrire(0x1C, 0x10);                       // accelerometre +-8 g
  return true;
}

// v[0..5] = accX, accY, accZ (m/s2), gyrX, gyrY, gyrZ (deg/s)
bool mpuLire(float *v) {
  Wire.beginTransmission(MPU_ADDR);
  Wire.write(0x3B);                            // accelerometre (6), temperature (2), gyroscope (6)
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


// =====================================
// TACHE 1 : ECHANTILLONNAGE (50 Hz)
// =====================================

void tacheMPU(void *param) {

  const TickType_t periode = pdMS_TO_TICKS((uint32_t)EI_CLASSIFIER_INTERVAL_MS);   // 20 ms
  TickType_t reveil = xTaskGetTickCount();
  uint32_t dernierEssai = 0;
  int echecs = 0;
  bool absentSignale = false;

  for (;;) {

    vTaskDelayUntil(&reveil, periode);

    if (!mpuOK) {                                  // absent -> nouvel essai toutes les secondes
      if (millis() - dernierEssai < 1000) continue;
      dernierEssai = millis();
      busI2CReparer();                             // au cas ou le bus I2C serait bloque
      if (mpuDemarrer()) {
        xSemaphoreTake(mutexTampon, portMAX_DELAY);
        indexEcriture = 0;
        nbEchantillons = 0;
        xSemaphoreGive(mutexTampon);
        mpuOK = true;
        absentSignale = false;
        echecs = 0;
        Serial.println("[MPU] OK : l'IA demarre dans 2 s");
      }
      else if (!absentSignale) {
        absentSignale = true;
        Serial.println("[MPU] Introuvable : verifier le cablage (SDA 21, SCL 22, 3V3, GND)");
      }
      reveil = xTaskGetTickCount();
      continue;
    }

    float v[6];
    if (!mpuLire(v)) {
      if (++echecs >= 5) { mpuOK = false; Serial.println("[MPU] Ne repond plus"); }
      continue;
    }
    echecs = 0;

    xSemaphoreTake(mutexTampon, portMAX_DELAY);
    for (int k = 0; k < 6; k++) tampon[indexEcriture++] = v[k];
    if (indexEcriture >= TAILLE_FENETRE) indexEcriture = 0;
    if (nbEchantillons < EI_CLASSIFIER_RAW_SAMPLE_COUNT) nbEchantillons++;
    xSemaphoreGive(mutexTampon);
  }
}


// =====================================
// TACHE 2 : IA DES GESTES (toutes les 0,5 s)
// =====================================

void tacheIA(void *param) {

  static float fenetre[TAILLE_FENETRE];
  static ei_impulse_result_t result;
  static char ligne[256];

  TickType_t reveil = xTaskGetTickCount();

  for (;;) {

    vTaskDelayUntil(&reveil, pdMS_TO_TICKS(PAS_INFERENCE_MS));

    // 1) Copie des 2 dernieres secondes, du plus ancien au plus recent
    bool pret;
    xSemaphoreTake(mutexTampon, portMAX_DELAY);
    pret = mpuOK && nbEchantillons >= EI_CLASSIFIER_RAW_SAMPLE_COUNT;
    if (pret) {
      for (size_t i = 0; i < TAILLE_FENETRE; i++) fenetre[i] = tampon[(indexEcriture + i) % TAILLE_FENETRE];
    }
    xSemaphoreGive(mutexTampon);
    if (!pret) continue;

    // 2) Inference (Spectral Analysis + reseau de neurones + anomalies)
    signal_t signal;
    if (numpy::signal_from_buffer(fenetre, TAILLE_FENETRE, &signal) != 0) continue;

    uint32_t t0 = micros();
    EI_IMPULSE_ERROR err = run_classifier(&signal, &result, false);
    float dureeMs = (micros() - t0) / 1000.0f;
    if (err != EI_IMPULSE_OK) {
      Serial.printf("[IA] Erreur run_classifier (%d)\n", (int)err);
      continue;
    }

    // 3) Classe la plus probable
    size_t m = 0;
    for (size_t i = 1; i < EI_CLASSIFIER_LABEL_COUNT; i++) {
      if (result.classification[i].value > result.classification[m].value) m = i;
    }

    Resultat r;
    strncpy(r.classe, result.classification[m].label, sizeof(r.classe) - 1);
    r.classe[sizeof(r.classe) - 1] = '\0';
    r.confiance = result.classification[m].value;
    r.dureeMs = dureeMs;
#if EI_CLASSIFIER_HAS_ANOMALY
    r.anomalie = result.anomaly;
#else
    r.anomalie = 0;
#endif

    // 4) Moniteur serie : classe, confiance, temps d'inference + tous les scores
    int n = snprintf(ligne, sizeof(ligne), "[IA] %s (confiance %.2f) | inference %.1f ms (DSP %d + NN %d) |",
                     r.classe, r.confiance, r.dureeMs,
                     (int)result.timing.dsp, (int)result.timing.classification);
    for (size_t i = 0; i < EI_CLASSIFIER_LABEL_COUNT && n < (int)sizeof(ligne); i++) {
      n += snprintf(ligne + n, sizeof(ligne) - n, " %s %.2f",
                    result.classification[i].label, result.classification[i].value);
    }
#if EI_CLASSIFIER_HAS_ANOMALY
    if (n < (int)sizeof(ligne)) snprintf(ligne + n, sizeof(ligne) - n, " | anomalie %.2f", r.anomalie);
#endif
    Serial.println(ligne);

    xQueueOverwrite(fileResultats, &r);
  }
}


// =====================================
// TACHE 3 : WIFI + MQTT
// =====================================

void tacheMQTT(void *param) {

  Resultat r;
  char json[160];
  uint32_t dernierEssai = 0;

  WiFi.begin(ssid, password);
  client.setServer(mqtt_server, 1883);

  for (;;) {

    vTaskDelay(pdMS_TO_TICKS(20));
    if (WiFi.status() != WL_CONNECTED) continue;

    if (!client.connected()) {
      if (dernierEssai != 0 && millis() - dernierEssai < 5000) continue;
      dernierEssai = millis();
      Serial.print("[MQTT] Connexion... ");
      Serial.println(client.connect(MQTT_CLIENT_ID) ? "OK" : "echec, nouvel essai dans 5 s");
      continue;
    }
    client.loop();

    if (xQueueReceive(fileResultats, &r, 0) == pdTRUE) {
      snprintf(json, sizeof(json),
               "{\"classe\":\"%s\",\"confiance\":%.2f,\"temps_ms\":%.1f,\"anomalie\":%.2f}",
               r.classe, r.confiance, r.dureeMs, r.anomalie);
      client.publish(TOPIC_PILULIER, json);
    }
  }
}


// =====================================
// INITIALISATION
// =====================================

void setup() {

  Serial.begin(115200);
  Wire.begin(MPU_SDA, MPU_SCL, 400000);        // I2C rapide (400 kHz)

  fileResultats = xQueueCreate(1, sizeof(Resultat));
  mutexTampon   = xSemaphoreCreateMutex();

  Serial.printf("[IA] Modele : %d classes, fenetre %d echantillons x %d axes, %d Hz\n",
                EI_CLASSIFIER_LABEL_COUNT, EI_CLASSIFIER_RAW_SAMPLE_COUNT, NB_AXES, (int)EI_CLASSIFIER_FREQUENCY);

  //                      fonction    nom          pile   param prio handle     coeur
  xTaskCreatePinnedToCore(tacheMPU,  "tacheMPU",  4096,  NULL, 3,   NULL,      1);
  xTaskCreatePinnedToCore(tacheIA,   "tacheIA",   16384, NULL, 1,   &handleIA, 1);
  xTaskCreatePinnedToCore(tacheMQTT, "tacheMQTT", 8192,  NULL, 1,   NULL,      0);

  Serial.println("ESP32 Noeud pilulier initialise (3 taches FreeRTOS)");
}


// =====================================
// BOUCLE : memoire toutes les 30 s (pour le wiki)
// =====================================

void loop() {
  static uint32_t dernier = 0;
  if (millis() - dernier >= 30000) {
    dernier = millis();
    Serial.printf("[PERF] RAM libre %u o (minimum %u o) | pile libre tacheIA %u o | Flash utilisee %u o sur %u o\n",
                  (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getMinFreeHeap(),
                  (unsigned)uxTaskGetStackHighWaterMark(handleIA), (unsigned)ESP.getSketchSize(),
                  (unsigned)(ESP.getSketchSize() + ESP.getFreeSketchSpace()));
  }
  vTaskDelay(pdMS_TO_TICKS(1000));
}
