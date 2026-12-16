// =====================================================================
//  ESP32 n°3 "NOEUD D'ALARME" : LED rouge, LED verte, buzzer, bouton (via MQTT)
//
//  Ce noeud ne decide rien : c'est Node-RED qui decide.
//   - les LED et le buzzer obeissent aux ordres recus en MQTT
//   - le bouton envoie son etat (appuye / relache) en MQTT
//
//  Topics MQTT :
//   recu   "seb/pilotage/mode" : "OFF" / "RAPPEL" / "ALARME"  (onglet TinyML, retain)
//            RAPPEL = "prenez votre pilule"   ALARME = pilule non prise, pilulier
//            tombe, double prise ou FA persistante
//   recu   "seb/led_verte/cmd" : "ON" / "OFF"  rythme cardiaque NORMAL (decide par Node-RED :
//            IA cardiaque = "normal" ; en partie 1 : pouls entre 50 et 100 bpm)
//   recu   "seb/alarme/cmd"    : "ON" / "OFF"  (alarme cardiaque de la partie 1)
//   recu   "seb/led/cmd"       : "on" / "off"  (bouton LED du dashboard, partie 1)
//   envoye "seb/bouton"        : "appuye" / "relache" (a chaque changement)
//   -> le bouton acquitte les alarmes : les onglets Node-RED ecoutent "seb/bouton"
//
//  LED VERTE : allumee UNIQUEMENT quand le rythme cardiaque est normal (dans tous les modes).
//  LED ROUGE + BUZZER (par ordre de priorite) :
//   1. ALARME (TinyML)   -> LED rouge qui clignote vite + SIRENE (son qui monte et descend)
//   2. alarme cardiaque  -> LED rouge qui clignote + son a 2 tons "pin-pon"      (partie 1)
//   3. RAPPEL (TinyML)   -> LED rouge qui clignote lentement + "ding-dong" toutes les 3 s
//   4. sinon             -> LED rouge = bouton du dashboard (partie 1), buzzer muet
//
//  Au demarrage : TEST du montage -> LED ROUGE 1 s, puis LED VERTE 1 s, puis sirene 1 s.
//  Si la couleur ne correspond pas au message du moniteur serie, echangez les numeros
//  LED_ROUGE_PIN et LED_VERTE_PIN ci-dessous (ou les 2 fils).
//
//  Cablage (a adapter a votre montage) :
//   - LED rouge : GPIO25 (D2) -> resistance 220 ohms -> patte longue de la LED,
//                 patte courte -> GND
//   - LED verte : GPIO27 (D4) -> resistance 220 ohms -> patte longue,
//                 patte courte -> GND
//   - Buzzer    : GPIO23 (MOSI) -> + du buzzer (ou broche S d'un module),
//                 - du buzzer -> GND (module 3 broches : + sur 3V3)
//   - Bouton    : GPIO26 (D3) -> bouton -> GND (resistance de pull-up interne)
//
//  Bibliotheque a installer : PubSubClient (Nick O'Leary)
// =====================================================================

#include <WiFi.h>
#include <PubSubClient.h>

// ---------- A MODIFIER ----------
const char *ssid        = "xxxx";
const char *password    = "xxxx";
const char *mqtt_server = "192.168.X.X";   // IP de la Raspberry

#define MQTT_CLIENT_ID   "ESP32_Alarme_SEB"   // different sur chaque ESP32
#define TOPIC_LED_CMD    "seb/led/cmd"
#define TOPIC_ALARME_CMD "seb/alarme/cmd"
#define TOPIC_BOUTON     "seb/bouton"
#define TOPIC_LED_VERTE  "seb/led_verte/cmd"
#define TOPIC_MODE       "seb/pilotage/mode"

// ---------- Broches ----------
#define LED_ROUGE_PIN  25   // si au demarrage c'est la verte qui s'allume pendant "LED ROUGE",
#define LED_VERTE_PIN  27   //   echangez ces 2 numeros (25 <-> 27)
#define BUTTON_PIN     26
#define BUZZER_PIN     23   // MOSI

// Type de buzzer :
//  1 = buzzer PASSIF : il faut lui envoyer une frequence (il fait "clic" / "tic tac" sinon)
//      -> permet une vraie sirene (recommande)
//  0 = buzzer ACTIF  : il sonne tout seul a une seule note quand on l'alimente
#define BUZZER_PASSIF  1

// Sons (buzzer passif). Un buzzer passif est le plus fort entre 2 000 et 4 000 Hz.
#define SIRENE_F_MIN     1200   // Hz : la sirene monte de F_MIN a F_MAX...
#define SIRENE_F_MAX     2800
#define SIRENE_PERIODE    600   // ms : ...puis redescend (un "wiou" toutes les 0,6 s)
#define PINPON_F1        2000   // Hz : alarme cardiaque de la partie 1, 2 tons
#define PINPON_F2        1400
#define PINPON_DUREE      350   // ms par ton
#define DING_F           1568   // Hz : rappel "ding-dong" (sol puis mi)
#define DONG_F           1319
#define INTERVALLE_RAPPEL 3000  // ms : un ding-dong toutes les 3 s

// Clignotement de la LED rouge
#define PERIODE_ALARME       125   // ms (alarme TinyML : tres vite)
#define PERIODE_CLIGNOTEMENT 250   // ms (alarme cardiaque, partie 1)
#define PERIODE_RAPPEL       500   // ms (rappel : lentement)

WiFiClient espClient;
PubSubClient client(espClient);

bool alarmeActive = false;   // ordre d'alarme recu de Node-RED
bool alarmeTinyML = false;   // mode ALARME recu de l'onglet TinyML
bool rappel       = false;   // mode RAPPEL recu de l'onglet TinyML
bool ledDemandee  = false;   // etat demande par le dashboard
bool ledVerte     = false;   // rythme cardiaque normal (ordre de Node-RED)

int etatBouton = HIGH;       // HIGH = relache (INPUT_PULLUP)

unsigned long dernierEssaiMQTT    = 0;


// =====================================
// BUZZER
// =====================================
// Le buzzer passif est commande par le PWM de l'ESP32 (LEDC) : ledcWriteTone(frequence).
// La facon d'appeler LEDC a change avec la version 3 du support ESP32 de l'IDE Arduino.

#if defined(ESP_ARDUINO_VERSION_MAJOR) && ESP_ARDUINO_VERSION_MAJOR >= 3
  #define LEDC_V3 1
#else
  #define LEDC_V3 0
  #define CANAL_BUZZER 0
#endif

int frequenceActuelle = -1;
void jouer(int frequence);   // (declaree plus bas)

void buzzerDemarrer() {
#if BUZZER_PASSIF
#if LEDC_V3
  ledcAttach(BUZZER_PIN, 2000, 8);
#else
  ledcSetup(CANAL_BUZZER, 2000, 8);
  ledcAttachPin(BUZZER_PIN, CANAL_BUZZER);
#endif
#else
  pinMode(BUZZER_PIN, OUTPUT);
#endif
  jouer(0);
}

// frequence en Hz, 0 = silence (buzzer actif : toute frequence > 0 = il sonne)
void jouer(int frequence) {
  if (frequence == frequenceActuelle) return;   // rien a changer
  frequenceActuelle = frequence;
#if BUZZER_PASSIF
#if LEDC_V3
  ledcWriteTone(BUZZER_PIN, frequence);
#else
  ledcWriteTone(CANAL_BUZZER, frequence);
#endif
#else
  digitalWrite(BUZZER_PIN, frequence > 0 ? HIGH : LOW);
#endif
}

// SIRENE : le son monte puis redescend en continu (comme une alarme)
int sonSirene(unsigned long t) {
#if BUZZER_PASSIF
  unsigned long p = t % SIRENE_PERIODE;
  unsigned long demi = SIRENE_PERIODE / 2;
  long ecart = (p < demi) ? (long)p : (long)(SIRENE_PERIODE - p);      // 0 -> demi -> 0
  int f = SIRENE_F_MIN + (int)((long)(SIRENE_F_MAX - SIRENE_F_MIN) * ecart / (long)demi);
  return (f / 25) * 25;                         // par pas de 25 Hz (moins de reglages du PWM)
#else
  return ((t / 100) % 2) ? 1 : 0;              // buzzer actif : bips tres rapides
#endif
}

// PIN-PON : 2 tons qui alternent (alarme cardiaque de la partie 1)
int sonPinPon(unsigned long t) {
#if BUZZER_PASSIF
  return ((t / PINPON_DUREE) % 2) ? PINPON_F2 : PINPON_F1;
#else
  return ((t / PINPON_DUREE) % 2) ? 1 : 0;
#endif
}

// DING-DONG toutes les 3 s (rappel "prenez votre pilule")
int sonRappel(unsigned long t) {
  unsigned long p = t % INTERVALLE_RAPPEL;
  if (p < 180) return DING_F;
  if (p < 450) return DONG_F;
  return 0;
}


// =====================================
// LED + BUZZER
// =====================================

void mettreAJourSorties() {

  unsigned long t = millis();

  // LED verte : rythme cardiaque normal, quel que soit le mode
  digitalWrite(LED_VERTE_PIN, ledVerte ? HIGH : LOW);

  if (alarmeTinyML) {                           // 1. ALARME TinyML
    digitalWrite(LED_ROUGE_PIN, ((t / PERIODE_ALARME) % 2) ? HIGH : LOW);
    jouer(sonSirene(t));
  }
  else if (alarmeActive) {                      // 2. alarme cardiaque (partie 1)
    digitalWrite(LED_ROUGE_PIN, ((t / PERIODE_CLIGNOTEMENT) % 2) ? HIGH : LOW);
    jouer(sonPinPon(t));
  }
  else if (rappel) {                            // 3. RAPPEL
    digitalWrite(LED_ROUGE_PIN, ((t / PERIODE_RAPPEL) % 2) ? HIGH : LOW);
    jouer(sonRappel(t));
  }
  else {                                        // 4. normal
    digitalWrite(LED_ROUGE_PIN, ledDemandee ? HIGH : LOW);
    jouer(0);
  }
}

// Test du montage au demarrage : chaque sortie a son tour, avec un message
void testerMontage() {
  Serial.println("\n=== TEST DU MONTAGE ===");
  Serial.println("LED ROUGE allumee (1 s)  -> si c'est la verte : echangez LED_ROUGE_PIN et LED_VERTE_PIN");
  digitalWrite(LED_ROUGE_PIN, HIGH); delay(1000); digitalWrite(LED_ROUGE_PIN, LOW);
  Serial.println("LED VERTE allumee (1 s)");
  digitalWrite(LED_VERTE_PIN, HIGH); delay(1000); digitalWrite(LED_VERTE_PIN, LOW);
  Serial.println("SIRENE (1 s)  -> si on n'entend que des clics : verifiez BUZZER_PASSIF");
  unsigned long debut = millis();
  while (millis() - debut < 1000) { jouer(sonSirene(millis() - debut)); delay(5); }
  jouer(0);
  Serial.println("=== FIN DU TEST ===\n");
}


// =====================================
// BOUTON : envoie son etat a chaque changement (avec anti-rebond)
// =====================================

void publierBouton() {
  const char *etat = (etatBouton == LOW) ? "appuye" : "relache";
  client.publish(TOPIC_BOUTON, etat);
  Serial.printf("Bouton %s -> %s\n", etat, TOPIC_BOUTON);
}

void verifierBouton() {
  static unsigned long dernierChangement = 0;

  int lecture = digitalRead(BUTTON_PIN);

  if (lecture != etatBouton && millis() - dernierChangement > 50) {
    dernierChangement = millis();
    etatBouton = lecture;
    publierBouton();
  }
}


// =====================================
// MQTT
// =====================================

// Appelee a chaque message recu de Node-RED
void callback(char *topic, byte *message, unsigned int length) {

  String msg;
  for (unsigned int i = 0; i < length; i++) {
    msg += (char)message[i];
  }

  Serial.printf("Message recu sur %s : %s\n", topic, msg.c_str());

  String t = String(topic);

  if (t == TOPIC_LED_CMD) {
    if (msg == "on")  ledDemandee = true;
    if (msg == "off") ledDemandee = false;
  }
  else if (t == TOPIC_LED_VERTE) {
    if (msg == "ON")  ledVerte = true;
    if (msg == "OFF") ledVerte = false;
    Serial.println(ledVerte ? "Rythme normal : LED verte allumee" : "Rythme non normal : LED verte eteinte");
  }
  else if (t == TOPIC_ALARME_CMD) {
    if (msg == "ON") {
      alarmeActive = true;
      Serial.println("ALARME : frequence cardiaque anormale !");
    }
    if (msg == "OFF") {
      alarmeActive = false;
      Serial.println("Alarme arretee");
    }
  }
  else if (t == TOPIC_MODE) {
    alarmeTinyML = (msg == "ALARME");
    rappel       = (msg == "RAPPEL");
    if (alarmeTinyML) Serial.println("ALARME TinyML : intervention necessaire !");
    else if (rappel)  Serial.println("RAPPEL : prenez votre pilule");
    else              Serial.println("Mode normal");
  }
}

// Reconnexion sans bloquer (le bouton et la LED restent actifs)
void maintenirMQTT() {

  if (client.connected()) {
    client.loop();
    return;
  }

  if (dernierEssaiMQTT != 0 && millis() - dernierEssaiMQTT < 5000) return;
  dernierEssaiMQTT = millis();

  Serial.print("Connexion MQTT... ");
  if (client.connect(MQTT_CLIENT_ID)) {
    Serial.println("OK");
    client.subscribe(TOPIC_LED_CMD);
    client.subscribe(TOPIC_ALARME_CMD);
    client.subscribe(TOPIC_LED_VERTE);
    client.subscribe(TOPIC_MODE);
    publierBouton();   // envoie l'etat actuel du bouton
  }
  else {
    Serial.printf("echec (rc=%d), nouvel essai dans 5 s\n", client.state());
  }
}

void setup_wifi() {
  Serial.print("Connexion a ");
  Serial.println(ssid);

  WiFi.begin(ssid, password);
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }

  Serial.print("\nWiFi connecte, IP : ");
  Serial.println(WiFi.localIP());
}


// =====================================
// INITIALISATION
// =====================================

void setup() {

  Serial.begin(115200);

  pinMode(LED_ROUGE_PIN, OUTPUT);
  digitalWrite(LED_ROUGE_PIN, LOW);
  pinMode(BUTTON_PIN, INPUT_PULLUP);
  pinMode(LED_VERTE_PIN, OUTPUT);
  digitalWrite(LED_VERTE_PIN, LOW);
  buzzerDemarrer();
  testerMontage();

  setup_wifi();
  client.setServer(mqtt_server, 1883);
  client.setCallback(callback);

  Serial.println("ESP32 Noeud d'alarme initialise");
}


// =====================================
// BOUCLE PRINCIPALE (rien ne bloque)
// =====================================

void loop() {
  maintenirMQTT();
  verifierBouton();
  mettreAJourSorties();
}
