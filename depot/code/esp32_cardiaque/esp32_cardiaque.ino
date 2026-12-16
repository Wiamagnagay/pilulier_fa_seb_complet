// =====================================================================
//  ESP32 n°1 "NOEUD CARDIAQUE" : ECG (SparkFun AD8232) + IA FIBRILLATION AURICULAIRE
//
//  1. lit l'ECG a 250 Hz (sortie analogique de l'AD8232)
//  2. detecte chaque battement (pic R) sur la carte -> intervalle R-R
//  3. IA Edge Impulse : fenetre des 20 derniers battements (rr, drr)
//     -> normal / fa (critique) / bruit, apres chaque 2 nouveaux battements
//     La FA se reconnait a ses intervalles R-R "irregulierement irreguliers".
//
//  MQTT :
//   publie "seb/coeur/resultat" {"classe":"fa","confiance":0.93,"temps_ms":1.4,"bpm":112,"source":"capteur"}
//   publie "seb/coeur/donnees"  {"bpm":72,"electrodes":"ok","source":"capteur"}   (toutes les 2 s)
//   publie "seb/coeur/ecg"      [25 valeurs]  (trace ECG a 50 Hz pour le dashboard, toutes les 0,5 s)
//   recoit "seb/coeur/demo"     "fa" / "normal" / "stop" : rejoue un ECG REEL du jeu de test
//                               PhysioNet (fichier demo_ecg.h). Le calcul reste sur l'ESP32.
//
//  FreeRTOS : 3 taches
//   - tacheECG  (coeur 1, prio 3) : 1 echantillon / 4 ms + detection des battements
//   - tacheIA   (coeur 1, prio 1) : inference Edge Impulse
//   - tacheMQTT (coeur 0, prio 1) : WiFi + MQTT
//
//  Cablage AD8232 (SparkFun SEN-12650) -> ESP32 FireBeetle :
//   3.3V -> 3V3   GND -> GND   OUTPUT -> GPIO36 (A0)   LO+ -> GPIO34 (A2)   LO- -> GPIO35 (A3)
//   (entrees de l'ADC1 obligatoires : l'ADC2 ne marche pas quand le WiFi est actif)
//   Electrodes : rouge (RA) bras droit, jaune (LA) bras gauche, vert (RL) jambe droite / bas du ventre
//   SECURITE : ESP32 alimente par USB depuis un ordinateur PORTABLE SUR BATTERIE ou une batterie externe,
//   jamais par un appareil branche sur le secteur pendant qu'on porte les electrodes.
//
//  Bibliotheques : PubSubClient + bibliotheque Edge Impulse (projet "ecg_fa_seb")
//  Fichiers a cote : detecteur_r.h, demo_ecg.h
// =====================================================================

#include <WiFi.h>
#include <PubSubClient.h>
#include <ecg_fa_seb_inferencing.h>
#include "detecteur_r.h"
#include "demo_ecg.h"

// ---------- A MODIFIER ----------
const char *ssid        = "xxxx";
const char *password    = "xxxx";
const char *mqtt_server = "192.168.X.X";   // IP de la Raspberry

#define MQTT_CLIENT_ID "ESP32_Cardiaque_SEB"
#define TOPIC_RESULTAT "seb/coeur/resultat"
#define TOPIC_DONNEES  "seb/coeur/donnees"
#define TOPIC_ECG      "seb/coeur/ecg"
#define TOPIC_DEMO     "seb/coeur/demo"

// ---------- AD8232 ----------
#define ECG_PIN      36
#define LO_PLUS_PIN  34
#define LO_MOINS_PIN 35
#define FS           250       // Hz : 1 echantillon toutes les 4 ms
#define ANTI_REBOND  50        // electrodes : etat stable pendant 50 echantillons (0,2 s)

// ---------- IA ----------
#define RR_MIN        200      // ms (memes bornes que le script Python)
#define RR_MAX        2500
#define PAS_BATTEMENTS 2       // une inference tous les 2 nouveaux battements
#define NB_BATTEMENTS EI_CLASSIFIER_RAW_SAMPLE_COUNT          // 20
#define TAILLE_FENETRE EI_CLASSIFIER_DSP_INPUT_FRAME_SIZE     // 20 x 2 = 40

#if EI_CLASSIFIER_RAW_SAMPLES_PER_FRAME != 2
#error "Le modele cardiaque doit avoir 2 axes : rr, drr"
#endif


// =====================================
// DONNEES PARTAGEES
// =====================================

struct Fenetre {               // 20 battements a analyser
  float valeurs[TAILLE_FENETRE];
  int bpm;
  bool demo;
};

struct Resultat {
  char classe[16];
  float confiance;
  float dureeMs;
  int bpm;
  bool demo;
};

QueueHandle_t fileFenetres;     // tacheECG -> tacheIA
QueueHandle_t fileResultats;    // tacheIA  -> tacheMQTT
TaskHandle_t handleIA = NULL;

volatile int  bpmActuel = 0;
volatile bool electrodesOK = false;
volatile int  demoDemandee = -1;      // index du clip a rejouer (-1 = capteur)
volatile bool demoEnCours = false;

// Trace ECG pour le dashboard (50 Hz)
#define NB_TRACE 25
float trace[NB_TRACE];
volatile int nbTrace = 0;
portMUX_TYPE verrouTrace = portMUX_INITIALIZER_UNLOCKED;

WiFiClient espClient;
PubSubClient client(espClient);


// =====================================
// TACHE 1 : ECG A 250 Hz + BATTEMENTS
// =====================================

void tacheECG(void *param) {

  static DetecteurR detecteur(FS);
  static float rr[NB_BATTEMENTS], drr[NB_BATTEMENTS];
  int index = 0, nbRR = 0, compteur = 0, rrPrecedent = -1;
  int clip = -1;
  int rebond = 0;                 // anti-rebond des broches LO+ / LO-
  uint32_t dernierRappel = 0;     // message "electrode decollee" toutes les 5 s
  uint32_t posClip = 0;
  int sousEchantillon = 0;

  TickType_t reveil = xTaskGetTickCount();

  auto recommencer = [&]() {
    detecteur.reinitialiser();
    index = nbRR = compteur = 0;
    rrPrecedent = -1;
    bpmActuel = 0;
  };

  for (;;) {

    vTaskDelayUntil(&reveil, pdMS_TO_TICKS(1000 / FS));   // 4 ms

    // 1) Changement de source (capteur <-> ECG de demonstration)
    if (demoDemandee != clip) {
      clip = demoDemandee;
      posClip = 0;
      demoEnCours = (clip >= 0);
      recommencer();
      Serial.println(clip >= 0 ? "[DEMO] Rejeu d'un ECG reel du jeu de test PhysioNet"
                               : "[ECG] Retour a l'AD8232");
    }

    // 2) Un echantillon
    double x;
    if (clip >= 0) {
#if DEMO_DISPONIBLE
      x = DEMO_ECG[clip][posClip];
      if (++posClip >= DEMO_TAILLE[clip]) demoDemandee = -1;   // fin du clip -> capteur
#else
      x = 0;
      (void)posClip;
      demoDemandee = -1;                                      // demo_ecg.h vide
#endif
    }
    else {
      // Electrodes : LO+ et LO- passent a 1 quand une electrode ne touche plus la peau.
      // Anti-rebond : on ne change d'etat que si la lecture reste la meme pendant 0,2 s,
      // pour ne pas tout recommencer a chaque petit faux contact.
      int loPlus = digitalRead(LO_PLUS_PIN), loMoins = digitalRead(LO_MOINS_PIN);
      bool ok = (loPlus == LOW && loMoins == LOW);
      if (ok != electrodesOK) {
        if (++rebond >= ANTI_REBOND) {
          rebond = 0;
          electrodesOK = ok;
          recommencer();
          if (ok) Serial.println("[ECG] Electrodes OK : analyse en cours (20 battements avant le 1er resultat)");
          dernierRappel = millis() - 5000;              // affiche tout de suite si decollee
        }
      }
      else rebond = 0;
      if (!electrodesOK) {
        if (millis() - dernierRappel >= 5000) {         // rappel toutes les 5 s
          dernierRappel = millis();
          Serial.printf("[ECG] Electrode decollee : analyse en pause (LO+=%d, LO-=%d)\n", loPlus, loMoins);
        }
        continue;
      }
      x = analogRead(ECG_PIN);
    }

    // 3) Trace pour le dashboard : 1 echantillon sur 5 (50 Hz)
    if (++sousEchantillon >= 5) {
      sousEchantillon = 0;
      portENTER_CRITICAL(&verrouTrace);
      if (nbTrace < NB_TRACE) trace[nbTrace++] = (float)x;
      portEXIT_CRITICAL(&verrouTrace);
    }

    // 4) Battement ?
    if (!detecteur.ajouter(x) || detecteur.rrMs <= 0) continue;

    int r = (int)lround(fmin(fmax(detecteur.rrMs, RR_MIN), RR_MAX));
    int d = (rrPrecedent < 0) ? 0 : r - rrPrecedent;
    rrPrecedent = r;
    rr[index] = r;
    drr[index] = d;
    index = (index + 1) % NB_BATTEMENTS;
    if (nbRR < NB_BATTEMENTS) nbRR++;

    // pouls = moyenne des 8 derniers R-R
    float somme = 0;
    int n = nbRR < 8 ? nbRR : 8;
    for (int k = 1; k <= n; k++) somme += rr[(index - k + NB_BATTEMENTS) % NB_BATTEMENTS];
    bpmActuel = (int)lround(60000.0 / (somme / n));

    // 5) Fenetre complete -> analyse tous les 2 battements
    if (nbRR >= NB_BATTEMENTS && ++compteur >= PAS_BATTEMENTS) {
      compteur = 0;
      Fenetre f;
      for (int k = 0; k < NB_BATTEMENTS; k++) {        // du plus ancien au plus recent
        int j = (index + k) % NB_BATTEMENTS;
        f.valeurs[2 * k] = rr[j];
        f.valeurs[2 * k + 1] = drr[j];
      }
      f.bpm = bpmActuel;
      f.demo = (clip >= 0);
      xQueueOverwrite(fileFenetres, &f);
    }
  }
}


// =====================================
// TACHE 2 : IA FA (Edge Impulse, sur la carte)
// =====================================

void tacheIA(void *param) {

  static Fenetre f;
  static ei_impulse_result_t result;
  static char ligne[200];

  for (;;) {

    if (xQueueReceive(fileFenetres, &f, portMAX_DELAY) != pdTRUE) continue;

    signal_t signal;
    if (numpy::signal_from_buffer(f.valeurs, TAILLE_FENETRE, &signal) != 0) continue;

    uint32_t t0 = micros();
    EI_IMPULSE_ERROR err = run_classifier(&signal, &result, false);
    float dureeMs = (micros() - t0) / 1000.0f;
    if (err != EI_IMPULSE_OK) {
      Serial.printf("[IA] Erreur run_classifier (%d)\n", (int)err);
      continue;
    }

    size_t m = 0;
    for (size_t i = 1; i < EI_CLASSIFIER_LABEL_COUNT; i++) {
      if (result.classification[i].value > result.classification[m].value) m = i;
    }

    Resultat r;
    strncpy(r.classe, result.classification[m].label, sizeof(r.classe) - 1);
    r.classe[sizeof(r.classe) - 1] = '\0';
    r.confiance = result.classification[m].value;
    r.dureeMs = dureeMs;
    r.bpm = f.bpm;
    r.demo = f.demo;

    // Moniteur serie : classe, confiance, temps d'inference + tous les scores
    int n = snprintf(ligne, sizeof(ligne), "[IA] %s (confiance %.2f) | inference %.2f ms | %d bpm | %s |",
                     r.classe, r.confiance, r.dureeMs, r.bpm, r.demo ? "DEMO" : "capteur");
    for (size_t i = 0; i < EI_CLASSIFIER_LABEL_COUNT && n < (int)sizeof(ligne); i++) {
      n += snprintf(ligne + n, sizeof(ligne) - n, " %s %.2f",
                    result.classification[i].label, result.classification[i].value);
    }
    Serial.println(ligne);

    xQueueOverwrite(fileResultats, &r);
  }
}


// =====================================
// TACHE 3 : WIFI + MQTT
// =====================================

void callback(char *topic, byte *message, unsigned int length) {

  char texte[12];
  unsigned int n = length < sizeof(texte) - 1 ? length : sizeof(texte) - 1;
  memcpy(texte, message, n);
  texte[n] = '\0';

  if (strcmp(topic, TOPIC_DEMO) != 0) return;

  if (strcmp(texte, "stop") == 0) { demoDemandee = -1; return; }

#if DEMO_DISPONIBLE
  for (int i = 0; i < DEMO_NB; i++) {
    if (strcmp(texte, DEMO_CLASSE[i]) == 0) { demoDemandee = i; return; }
  }
  Serial.printf("[DEMO] Pas d'ECG de demonstration '%s' dans demo_ecg.h\n", texte);
#else
  Serial.println("[DEMO] demo_ecg.h est vide : lancez outils/ecg_vers_edgeimpulse.py");
#endif
}

void tacheMQTT(void *param) {

  Resultat r;
  char json[200];
  uint32_t dernierEtat = 0, derniereTrace = 0, dernierEssai = 0;

  WiFi.begin(ssid, password);
  client.setServer(mqtt_server, 1883);
  client.setCallback(callback);
  client.setBufferSize(512);

  for (;;) {

    vTaskDelay(pdMS_TO_TICKS(20));

    if (WiFi.status() != WL_CONNECTED) continue;

    if (!client.connected()) {
      if (millis() - dernierEssai < 5000 && dernierEssai != 0) continue;
      dernierEssai = millis();
      Serial.print("[MQTT] Connexion... ");
      if (client.connect(MQTT_CLIENT_ID)) {
        client.subscribe(TOPIC_DEMO);
        Serial.println("OK");
      }
      else {
        Serial.printf("echec (rc=%d)\n", client.state());
        continue;
      }
    }
    client.loop();

    // Resultat de l'IA
    if (xQueueReceive(fileResultats, &r, 0) == pdTRUE) {
      snprintf(json, sizeof(json),
               "{\"classe\":\"%s\",\"confiance\":%.2f,\"temps_ms\":%.2f,\"bpm\":%d,\"source\":\"%s\"}",
               r.classe, r.confiance, r.dureeMs, r.bpm, r.demo ? "demo" : "capteur");
      client.publish(TOPIC_RESULTAT, json);
    }

    // Etat toutes les 2 s
    if (millis() - dernierEtat >= 2000) {
      dernierEtat = millis();
      snprintf(json, sizeof(json), "{\"bpm\":%d,\"electrodes\":\"%s\",\"source\":\"%s\"}",
               bpmActuel, (electrodesOK || demoEnCours) ? "ok" : "decollees",
               demoEnCours ? "demo" : "capteur");
      client.publish(TOPIC_DONNEES, json);
    }

    // Trace ECG toutes les 0,5 s
    if (millis() - derniereTrace >= 500) {
      derniereTrace = millis();
      float copie[NB_TRACE];
      int nb;
      portENTER_CRITICAL(&verrouTrace);
      nb = nbTrace;
      for (int i = 0; i < nb; i++) copie[i] = trace[i];
      nbTrace = 0;
      portEXIT_CRITICAL(&verrouTrace);
      if (nb > 0) {
        int p = snprintf(json, sizeof(json), "[");
        for (int i = 0; i < nb && p < (int)sizeof(json) - 8; i++) {
          p += snprintf(json + p, sizeof(json) - p, i ? ",%d" : "%d", (int)copie[i]);
        }
        snprintf(json + p, sizeof(json) - p, "]");
        client.publish(TOPIC_ECG, json);
      }
    }
  }
}


// =====================================
// INITIALISATION
// =====================================

void setup() {

  Serial.begin(115200);
  pinMode(LO_PLUS_PIN, INPUT);
  pinMode(LO_MOINS_PIN, INPUT);
  analogReadResolution(12);

  fileFenetres  = xQueueCreate(1, sizeof(Fenetre));
  fileResultats = xQueueCreate(1, sizeof(Resultat));

  Serial.printf("[IA] Modele : %d classes, fenetre de %d battements x %d axes\n",
                EI_CLASSIFIER_LABEL_COUNT, NB_BATTEMENTS, (int)EI_CLASSIFIER_RAW_SAMPLES_PER_FRAME);

  //                      fonction    nom          pile   param prio handle     coeur
  xTaskCreatePinnedToCore(tacheECG,  "tacheECG",  4096,  NULL, 3,   NULL,      1);
  xTaskCreatePinnedToCore(tacheIA,   "tacheIA",   8192,  NULL, 1,   &handleIA, 1);
  xTaskCreatePinnedToCore(tacheMQTT, "tacheMQTT", 8192,  NULL, 1,   NULL,      0);

  Serial.println("ESP32 Noeud cardiaque initialise (3 taches FreeRTOS)");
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
