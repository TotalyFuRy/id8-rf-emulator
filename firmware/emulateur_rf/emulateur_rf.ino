// Émulateur du module RF du lecteur de cartes Initial D 8 (carte M21-R0 / MDK 332V-0),
// avec un lecteur PN532 (HW-147) et des cartes Mifare Classic 4K.
//
// Matériel : Pro Micro (ATmega32U4, 5 V, 16 MHz)
//   CN101 du distributeur (broches comptées depuis la masse) :
//     1 masse -> GND, 2 distributeur->module -> RX1 (broche 0), 3 module->distributeur -> TX0 (broche 1),
//     4, 5 (0 V) et 6 (5 V) non connectées, 7 +5 V -> VCC (sans l'USB branché en même temps)
//   PN532 HW-147 en I2C (interrupteurs : 1 = ON, 2 = OFF) : VCC 5 V, GND, SDA -> broche 2, SCL -> broche 3
//
// Liaison avec le distributeur : UART 18750 bauds 8E1, pas de trame (voir docs/PROTOCOLE.md).
// Le permis ID8 (2048 octets = 256 blocs de 8 octets) est rangé dans 128 blocs de données Mifare :
// secteurs 1 à 31 (3 blocs chacun), puis secteurs 32 à 34 (15 blocs chacun). Clé A d'usine (FF x 6).
//
// USB (moniteur série) : commandes texte pour graver ou lire une carte posée sur le PN532 :
//   uid | lire | ecrire NNN <16 caractères hexa> | trace 0/1 | carte [1k|4k] | cache | vierge [0|1|1k]
//   | inconnues [effacer] | version | init | scan | chrono N  (voir README.md)

#include <Wire.h>
#include <EEPROM.h>
#include "PN532_I2C_Rapide.h"        // interface I2C rapide (dossier du croquis) ; bibliothèque Elechouse PN532 requise
#include <PN532.h>

PN532_I2C_Rapide pn532i2c(Wire);
PN532 nfc(pn532i2c);

static uint8_t cle[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
static uint8_t uid[7], uidLen = 0;
static bool carteOk = false;        // carte sélectionnée et identifiée
static bool porteuse = false;
static int16_t secteurAuth = -1;    // secteur authentifié en cours
static bool carteVue = false;       // carte détectée récemment (2 détections ratées de suite -> false)
static uint8_t ratees = 0;
static uint16_t pointeur = 0;       // pointeur d'écriture (ED / 8D / CD)
static bool trace = false;      // 'trace 1' sur l'USB pour voir les octets reçus
static uint8_t tampon[16];
// Mode de rangement : 4K = tout le permis sur la carte ; 1K (essais) = blocs 0-89 sur la carte,
// blocs 90-160 dans l'EEPROM du Pro Micro (568 octets), blocs 161-255 reconstitués (zéros puis FF et 55 AA).
#define EE_MODE 1023                // octet d'EEPROM qui mémorise le mode ('1' = 1K, autre = 4K)
static bool mode1k = false;
static int16_t blocEnTampon = -1;   // bloc Mifare actuellement dans tampon (cache de lecture)

// ---------- correspondance blocs ID8 -> blocs Mifare 4K ----------
static uint8_t blocMifare(uint8_t i) {          // i = 0..127 (bloc Mifare de 16 octets du permis)
  if (i < 93) { uint8_t s = 1 + i / 3; return s * 4 + i % 3; }
  uint8_t j = i - 93, s = 32 + j / 15;
  return 128 + (s - 32) * 16 + j % 15;
}
static int16_t secteurDe(uint8_t b) { return b < 128 ? b / 4 : 32 + (b - 128) / 16; }

static bool selectionner() {
  secteurAuth = -1;
  blocEnTampon = -1;
  carteOk = false;
  for (uint8_t essai = 0; essai < 3 && !carteOk; essai++)        // la détection rate parfois du premier coup
    carteOk = nfc.readPassiveTargetID(PN532_MIFARE_ISO14443A, uid, &uidLen, 100);
  if (carteOk) { carteVue = true; ratees = 0; }
  return carteOk;
}

static bool authentifier(uint8_t b) {
  int16_t s = secteurDe(b);
  if (s == secteurAuth) return true;
  for (uint8_t essai = 0; essai < 2; essai++) {
    if (nfc.mifareclassic_AuthenticateBlock(uid, uidLen, b, 0, cle)) { secteurAuth = s; return true; }
    if (!selectionner()) return false;          // une authentification ratée désélectionne la carte
  }
  return false;
}

static bool lireMifare(uint8_t b, uint8_t *d) {
  if (!carteOk && !selectionner()) return false;
  if (!authentifier(b)) return false;
  if (nfc.mifareclassic_ReadDataBlock(b, d)) return true;
  secteurAuth = -1;
  return false;
}

static bool ecrireMifare(uint8_t b, uint8_t *d) {
  if (!carteOk && !selectionner()) return false;
  if (!authentifier(b)) return false;
  if (nfc.mifareclassic_WriteDataBlock(b, d)) return true;
  secteurAuth = -1;
  return false;
}

// bloc ID8 n (0..255, 8 octets)
static void blocReconstitue(uint16_t n, uint8_t *d8) {
  if (n < 236) memset(d8, 0x00, 8);
  else { memset(d8, 0xFF, 8); if (n == 255) { d8[6] = 0x55; d8[7] = 0xAA; } }
}
static bool lireBloc8(uint16_t n, uint8_t *d8) {
  if (n > 255) { memset(d8, 0, 8); return true; }
  if (mode1k && n >= 90) {
    if (n <= 160) { for (uint8_t i = 0; i < 8; i++) d8[i] = EEPROM.read((n - 90) * 8 + i); }
    else blocReconstitue(n, d8);
    return true;
  }
  uint8_t b = blocMifare(n / 2);
  if (b != blocEnTampon) {
    blocEnTampon = -1;
    if (!lireMifare(b, tampon)) return false;
    blocEnTampon = b;
  }
  memcpy(d8, tampon + (n & 1) * 8, 8);
  return true;
}
static bool blocDepuisCache(uint8_t m, uint8_t *d16);   // bloc Mifare m du permis (0..127) depuis le cache
static bool ecrireBloc8(uint16_t n, const uint8_t *d8) {
  if (n > 255) return false;
  if (mode1k && n >= 90) {
    if (n <= 160) for (uint8_t i = 0; i < 8; i++) EEPROM.update((n - 90) * 8 + i, d8[i]);
    return true;                                 // blocs 161-255 : reconstitués, l'écriture est ignorée
  }
  uint8_t b = blocMifare(n / 2), relu[16];
  for (uint8_t essai = 0; essai < 3; essai++) {  // écriture relue et comparée (une écriture peut être annoncée
    if (essai) selectionner();                   // réussie sans être faite), 3 essais
    // le bloc Mifare (16 o) contient 2 blocs ID8 : l'autre moitié vient du cache ou du tampon si possible,
    // sinon de la carte (une lecture Mifare de moins par écriture)
    if (essai || !(blocDepuisCache(n / 2, tampon) || blocEnTampon == b)) {
      blocEnTampon = -1;
      if (!lireMifare(b, tampon)) continue;
    }
    blocEnTampon = -1;
    memcpy(tampon + (n & 1) * 8, d8, 8);
    if (!ecrireMifare(b, tampon)) continue;
    if (lireMifare(b, relu) && !memcmp(relu, tampon, 16)) { blocEnTampon = b; return true; }
  }
  blocEnTampon = -1;
  return false;
}

// ---------- cache de la page 0 (en-tête, blocs ID8 0-15) ----------
// La routine de réglage du distributeur (D2) lit 0D 0000 avec un délai court (module d'origine : ~30 ms) ;
// une lecture Mifare de la page prend ~140 ms -> boucle sans fin. La page 0 est donc lue à l'avance,
// pendant les silences de la liaison, et servie depuis la RAM.
static uint8_t cache0[128];
static bool cache0Ok = false;
static uint8_t cacheUid[7], cacheUidLen = 0;
static uint32_t dernierOctet = 0, dernierPoll = 0;

static bool memeUid() { return cache0Ok && uidLen == cacheUidLen && !memcmp(uid, cacheUid, uidLen); }

// ---------- cache de lecture des pages 1 à 15 (RAM, avec lecture anticipée) ----------
// Le module d'origine répond vite (page : ~30 ms + 76 ms de transmission) et ne signale jamais « occupé » ; lire une
// page sur la Mifare prend 100-160 ms, et au-delà de ~200 ms le distributeur abandonne -> sessions perdues.
// NSLOTS pages gardées en RAM (la plus ancienne est remplacée), remplies au repos ; et pendant l'envoi d'une page
// (76 ms), la page suivante est lue sur la carte (le jeu lit les pages dans l'ordre). Les écritures du jeu y sont
// recopiées. Page 0 : cache0, permanent.
#define NSLOTS 5
static uint8_t slot[NSLOTS][128];
static int8_t slotPage[NSLOTS] = {-1, -1, -1, -1, -1};
static uint16_t slotAge[NSLOTS], ageCpt = 0;

static int8_t trouverSlot(uint8_t p) {
  for (uint8_t i = 0; i < NSLOTS; i++) if (slotPage[i] == (int8_t)p) return i;
  return -1;
}
static bool pageEnCache(uint8_t p) {
  if (!memeUid() || !carteVue) return false;
  return p == 0 || (p < 16 && trouverSlot(p) >= 0);
}
static const uint8_t *pagePtr(uint8_t p) {           // page en cache (pageEnCache(p) vrai)
  if (p == 0) return cache0;
  int8_t i = trouverSlot(p);
  slotAge[i] = ++ageCpt;
  return slot[i];
}
static uint8_t slotLibre(const uint8_t *exclu) {      // emplacement vide, sinon le plus ancien (sauf exclu)
  int8_t m = -1;
  for (uint8_t i = 0; i < NSLOTS; i++) {
    if (slot[i] == exclu) continue;
    if (slotPage[i] < 0) return i;
    if (m < 0 || (uint16_t)(ageCpt - slotAge[i]) > (uint16_t)(ageCpt - slotAge[m])) m = i;
  }
  return m;
}
static void viderSlots() { for (uint8_t i = 0; i < NSLOTS; i++) slotPage[i] = -1; }
// nouvelle carte (ou même carte retrouvée) dans cache0
static void adopterUid() {
  bool meme = cache0Ok && uidLen == cacheUidLen && !memcmp(uid, cacheUid, uidLen);
  memcpy(cacheUid, uid, uidLen); cacheUidLen = uidLen; cache0Ok = true; carteVue = true;
  if (!meme) viderSlots();
}
static void invaliderCache() { cache0Ok = false; viderSlots(); }
// écriture du jeu (bloc ID8 n) recopiée dans le cache
static void ecrireCache(uint16_t n, const uint8_t *d8) {
  if (!memeUid()) return;
  uint8_t p = n / 16, o = (n % 16) * 8;
  if (p == 0) { memcpy(cache0 + o, d8, 8); return; }
  int8_t i = trouverSlot(p);
  if (i >= 0) memcpy(slot[i] + o, d8, 8);
}
static void rangerPage(uint8_t p, const uint8_t *src) {
  if (p == 0 || p > 15 || !memeUid()) return;
  int8_t i = trouverSlot(p);
  if (i < 0) i = slotLibre(src);
  memcpy(slot[i], src, 128); slotPage[i] = p; slotAge[i] = ++ageCpt;
}
static bool blocDepuisCache(uint8_t m, uint8_t *d16) {
  uint8_t p = m / 8;
  if (!memeUid() || !(p == 0 || trouverSlot(p) >= 0)) return false;
  memcpy(d16, (p == 0 ? cache0 : slot[trouverSlot(p)]) + (m % 8) * 16, 16);
  return true;
}
// Lecture Mifare rapide pour l'anticipation : jamais de nouvelle sélection (trop longue) ; échec -> on abandonne.
static bool lireMifareRapide(uint8_t b, uint8_t *d) {
  if (!carteOk) return false;
  int16_t s = secteurDe(b);
  if (s != secteurAuth) {
    if (!nfc.mifareclassic_AuthenticateBlock(uid, uidLen, b, 0, cle)) { secteurAuth = -1; return false; }
    secteurAuth = s;
  }
  if (nfc.mifareclassic_ReadDataBlock(b, d)) return true;
  secteurAuth = -1;
  return false;
}
static uint8_t repOct[3], repN = 0;            // début de la réponse à la commande en cours (trace)
static uint16_t repTotal = 0;
static uint32_t anticipeMs = 0; static int8_t anticipePage = -1; static bool anticipeOk = false;
// Envoie 2B + page sans silence, en lisant pendant l'envoi la page suivante sur la carte (si elle n'est pas en cache).
static void envoyerPage(const uint8_t *pg, uint8_t suivante) {
  repOct[0] = 0x2B; repOct[1] = pg[0]; repOct[2] = pg[1]; repN = 3; repTotal = 129;
  uint8_t k = 0;
  Serial1.write(0x2B);
  while (k < 128 && Serial1.availableForWrite() > 0) Serial1.write(pg[k++]);
  anticipePage = -1;
  if (!mode1k && suivante <= 15 && !pageEnCache(suivante) && memeUid() && carteOk) {
    uint32_t t0 = millis();
    uint8_t s = slotLibre(pg), *dst = slot[s];
    slotPage[s] = -1;                              // emplacement pris : invalide tant que la page n'est pas complète
    bool ok = true;
    for (uint8_t i = 0; i < 8 && ok; i++) {
      while (k < 128 && Serial1.availableForWrite() > 0) Serial1.write(pg[k++]);   // pas de silence sur la liaison
      ok = lireMifareRapide(blocMifare(suivante * 8 + i), dst + i * 16);
    }
    blocEnTampon = -1;
    if (ok) { slotPage[s] = suivante; slotAge[s] = ++ageCpt; }
    anticipePage = suivante; anticipeOk = ok; anticipeMs = millis() - t0;
  }
  while (k < 128) Serial1.write(pg[k++]);
  Serial1.flush();
}

// ---------- Mifare d'usine -> carte ID8 vierge ----------
// Carte ID8 vierge (critères picodaemon 0x404710 -> résultat 04 « carte neuve ») : "BML " à 0x10, FF F0 x 4 à 0x30,
// "InitialD" à 0x40, AA 55 à 0x48, FF de 0x4A à 0x7F ; puis zéros jusqu'à 0x75F, FF jusqu'à 0x7FD, 55 AA à 0x7FE.
// Une Mifare d'usine a des blocs de données à zéro : seuls l'en-tête (blocs ID8 0-15) et la fin (236-255) sont écrits.
static bool autoVierge = true;              // 'vierge 0' sur l'USB pour désactiver
static bool autoVierge1k = false;           // en mode 1K, les blocs 90-160 (EEPROM) sont partagés avec le permis
                                            // existant : formatage automatique seulement après 'vierge 1k'
static void blocVierge(uint8_t n, uint8_t *d) {      // bloc ID8 n de la carte vierge, identifiant = UID Mifare
  static const uint8_t entete[0x50] PROGMEM = {
    0x03,0x36,0x00,0x01, 0,0,0,0, 0xF7,0x04,0x16,0x26,0x03,0x8A,0x03,0x88,
    'B','M','L',' ',0,0,0,0, 0,0,0,0,0,0,0,0,
    0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0x17,0xFF, 0,0,0,0, 0,0,0,0,
    0xFF,0xF0,0xFF,0xF0,0xFF,0xF0,0xFF,0xF0, 0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,
    'I','n','i','t','i','a','l','D', 0xAA,0x55,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF };
  if (n < 10) {
    memcpy_P(d, entete + n * 8, 8);
    if (n == 0) memcpy(d + 4, uid, 4);               // identifiant de la puce (0x04)
    if (n == 5) {                                    // numéro de carte (0x2C) : 23 bits au plus (jeu 0xa70c10 :
      d[4] = 0; d[5] = uid[1] & 0x7F; d[6] = uid[2]; d[7] = uid[3];   // >= 0x800000 -> « ----------- »)
    }
  } else if (n < 16) memset(d, 0xFF, 8);
  else blocReconstitue(n, d);                        // zéros, puis FF et 55 AA à la fin
}
static bool mifareVide(const uint8_t *d) { for (uint8_t i = 0; i < 16; i++) if (d[i]) return false; return true; }
// Formatage en tâche de fond : l'en-tête vierge est servi tout de suite depuis cache0 (RAM), et la carte est
// écrite bloc par bloc pendant les silences de la liaison, en reprenant où on s'était arrêté.
// Ordre : fin de carte (Mifare 127..118), puis en-tête 7..0 (contenu pris dans cache0, qui suit les écritures du jeu).
static bool fmtActif = false;
static uint8_t fmtUid[4];
static int8_t fmtIdx = -1;                           // prochain bloc Mifare à écrire
static uint8_t fmtEntete[128];                       // en-tête de la carte en cours de formatage (vierge + écritures
                                                     // du jeu) : survit au départ de la carte (impression) et à cache0
static bool fmtMemeCarte() { return fmtActif && uidLen == 4 && !memcmp(fmtUid, uid, 4); }

static bool vierge_autorise() { return autoVierge && (!mode1k || autoVierge1k) && uidLen == 4; }

static bool preparerVierge() {                       // carte d'en-tête nul détectée : en-tête vierge en RAM
  if (!vierge_autorise()) {
    if (trace && Serial) Serial.println(F("Mifare vide : formatage desactive"));
    return false;
  }
  if (fmtMemeCarte()) {                              // la carte revient (après impression) : on reprend tel quel
    memcpy(cache0, fmtEntete, 128);
    adopterUid();
    if (trace && Serial) Serial.println(F("formatage en cours : reprise"));
    return true;
  }
  for (uint8_t n = 0; n < 16; n++) blocVierge(n, fmtEntete + n * 8);
  memcpy(cache0, fmtEntete, 128);
  adopterUid();
  memcpy(fmtUid, uid, 4); fmtIdx = mode1k ? 7 : 127;
  fmtActif = true;
  if (mode1k) for (uint16_t n = 90; n <= 160; n++) for (uint8_t k = 0; k < 8; k++) EEPROM.update((n - 90) * 8 + k, 0);
  autoVierge1k = false;                              // une seule fois par autorisation
  if (trace && Serial) Serial.println(F("Mifare vide : carte ID8 vierge (en-tete en RAM, ecriture en cours)"));
  return true;
}

static bool continuerFormatage() {                   // écrit les blocs restants ; false si interrompu ou en échec
  while (fmtActif && fmtIdx >= 0) {
    if (Serial1.available()) return false;
    uint8_t d[16], relu[16];
    if (fmtIdx < 8) memcpy(d, fmtEntete + fmtIdx * 16, 16);
    else { blocVierge(fmtIdx * 2, d); blocVierge(fmtIdx * 2 + 1, d + 8); }
    // écriture relue et comparée : au changement de secteur, une écriture a été annoncée réussie sans être faite
    uint8_t b = blocMifare(fmtIdx);
    bool ok = false;
    for (uint8_t essai = 0; essai < 3 && !ok; essai++) {
      if (essai) selectionner();
      ok = ecrireMifare(b, d) && lireMifare(b, relu) && !memcmp(relu, d, 16);
    }
    blocEnTampon = -1;
    if (!ok) return false;
    fmtIdx = fmtIdx == 118 ? 7 : fmtIdx - 1;         // saute les blocs déjà à zéro (8..117)
  }
  if (fmtActif) { fmtActif = false; if (trace && Serial) Serial.println(F("carte ID8 vierge ecrite")); }
  return true;
}

// Pendant les silences de la liaison (> 200 ms sans octet) : détection de la carte toutes les 300 ms, formatage
// d'une Mifare vierge, puis remplissage du cache page par page (une page par passage, interruptible).
static uint8_t tamponPage[128];               // tampon du préchargement (hors pile)
static void prechargerSiInactif() {
  uint32_t t = millis();
  if (t - dernierOctet < 200) return;
  uint8_t *h = tamponPage, *page = tamponPage;
  if (t - dernierPoll >= 300) {
    dernierPoll = t;
    secteurAuth = -1; blocEnTampon = -1;
    carteOk = nfc.readPassiveTargetID(PN532_MIFARE_ISO14443A, uid, &uidLen, 50);
    if (!carteOk) { if (++ratees >= 2) carteVue = false; return; }   // cache gardé : la carte peut revenir
    ratees = 0;
    if (memeUid()) {                                 // même carte : finir un formatage commencé
      carteVue = true;
      if (fmtMemeCarte()) continuerFormatage();
      return;
    }
    if (fmtMemeCarte()) {                            // retour de la carte en cours de formatage : sans relire
      preparerVierge(); continuerFormatage(); return;   // l'en-tête (encore partiel) sur la carte
    }
    for (uint8_t i = 0; i < 8; i++) {                // 8 blocs Mifare = 16 blocs ID8
      if (Serial1.available()) return;               // une commande arrive : on abandonne, on reprendra
      if (!lireMifare(blocMifare(i), h + i * 16)) return;
      if (i == 0 && mifareVide(h)) {                 // en-tête à zéro : Mifare d'usine (ou formatage inachevé)
        if (preparerVierge()) continuerFormatage();
        return;
      }
    }
    memcpy(cache0, h, 128);
    adopterUid();
    if (trace && Serial) Serial.println(F("page 0 en cache"));
    return;
  }
  // remplissage du cache au repos : pages 1, 2, ... dans les emplacements vides (sans en chasser), une par passage
  if (!carteOk || !memeUid() || fmtActif || mode1k) return;
  for (uint8_t p = 1; p <= 13; p++) {
    if (trouverSlot(p) >= 0) continue;
    bool vide = false;
    for (uint8_t i = 0; i < NSLOTS; i++) if (slotPage[i] < 0) vide = true;
    if (!vide) return;
    for (uint8_t i = 0; i < 8; i++) {
      if (Serial1.available()) return;               // une commande arrive : on reprendra
      if (!lireMifare(blocMifare(p * 8 + i), page + i * 16)) { carteOk = false; return; }
    }
    blocEnTampon = -1;
    rangerPage(p, page);
    if (trace && Serial) { Serial.print(F("page ")); Serial.print(p); Serial.println(F(" en cache")); }
    return;
  }
}

static uint32_t initPN532() {
  nfc.begin();                                  // Wire.begin + réveil du PN532 (500 ms)
  Wire.setClock(400000);                        // le PN532 accepte 400 kHz
  uint32_t v = nfc.getFirmwareVersion();
  if (!v) { delay(50); v = nfc.getFirmwareVersion(); }   // second essai
  if (v) { nfc.SAMConfig(); nfc.setPassiveActivationRetries(0x05); }
  return v;
}

// ---------- liaison avec le distributeur ----------
static void envoyer(const uint8_t *d, uint8_t n) {
  for (uint8_t i = 0; i < n && repN < 3; i++) repOct[repN++] = d[i];
  repTotal += n;
  Serial1.write(d, n); Serial1.flush();
}
static void envoyer1(uint8_t a) { envoyer(&a, 1); }
static void envoyer2(uint8_t a, uint8_t b) { uint8_t t[2] = {a, b}; envoyer(t, 2); }
static void envoyerPtr() { uint8_t t[3] = {0x8B, (uint8_t)(pointeur >> 8), (uint8_t)pointeur}; envoyer(t, 3); }

static bool lireParam(uint8_t *d, uint8_t n) {            // octets de paramètre, 30 ms max chacun
  for (uint8_t i = 0; i < n; i++) {
    uint32_t t0 = millis();
    while (!Serial1.available()) if (millis() - t0 > 30) return false;
    d[i] = Serial1.read();
  }
  return true;
}
// Avale les octets de bourrage qui suivent une commande (4D + 8 zéros = 4,7 ms à 18 750 bauds) : attend que la
// ligne soit silencieuse 3 ms (un octet = 0,59 ms). Avant : 2 ms fixes, et les zéros restants étaient pris pour
// des commandes inconnues (réponses 2A 00 parasites qui brouillaient la réponse suivante).
static void vider() {
  uint32_t t = millis();
  while (millis() - t < 3) if (Serial1.available()) { Serial1.read(); t = millis(); }
}

static void log(const char *s, uint8_t c) {
  if (trace && Serial) { Serial.print(s); Serial.print(' '); Serial.println(c, HEX); }
}

// journal des commandes inconnues dans l'EEPROM (survit à la coupure) : 1000 = nombre, 1001..1020 = codes
const int EE_INC_N = 1000, EE_INC = 1001, EE_INC_MAX = 20;
static void noterInconnue(uint8_t c) {
  uint8_t n = EEPROM.read(EE_INC_N);
  if (n == 0xFF) n = 0;
  for (uint8_t i = 0; i < n && i < EE_INC_MAX; i++) if (EEPROM.read(EE_INC + i) == c) return;
  if (n < EE_INC_MAX) { EEPROM.update(EE_INC + n, c); EEPROM.update(EE_INC_N, n + 1); }
}

static void traiterCommande(uint8_t c) {
  uint8_t p[8];
  switch (c) {
    case 0xF7:                                   // réinitialisation
      porteuse = false; carteOk = false; secteurAuth = -1; pointeur = 0;
      delay(4); envoyer1(0x0A); break;
    case 0x38:                                   // début / fin de la routine de réglage
      delay(15); envoyer1(0x0A); break;
    case 0x28:                                   // porteuse en marche
      porteuse = true; delay(4); envoyer1(0x0A); break;
    case 0x48:                                   // état
      if (porteuse) envoyer1(0x0A); else envoyer2(0x1A, 0x40);   // [à vérifier] réponse porteuse allumée
      break;
    case 0x68:                                   // réglage 68 01 xx
      lireParam(p, 2); delay(2); envoyer1(0x0A); break;
    case 0x4D: {                                 // identification (+ 8 octets de bourrage éventuels)
      if (!porteuse) { envoyer2(0x1A, 0x40); break; }
      uint8_t r[9] = {0x0B};
      if (cache0Ok && carteVue) {                // carte vue au dernier passage à vide : réponse immédiate
        memcpy(uid, cacheUid, cacheUidLen); uidLen = cacheUidLen; carteOk = true;
        memcpy(r + 1, cache0, 8);
        vider(); envoyer(r, 9);
        break;
      }
      bool ok = selectionner() && lireBloc8(0, r + 1);
      if (ok && blocEnTampon == blocMifare(0) && mifareVide(tampon) && preparerVierge())
        memcpy(r + 1, cache0, 8);                // Mifare vierge : en-tête vierge servi depuis la RAM
      vider();
      if (ok) envoyer(r, 9); else envoyer2(0x4A, 0x01);
      break; }
    case 0x2D:                                   // authentification : identifiant + mot de passe ignoré
      lireParam(p, 8);
      if (!porteuse) envoyer2(0x1A, 0x60);
      else if (carteOk) envoyerPtr();            // 8B + pointeur : picodaemon lit toujours le pointeur après 8B
      else envoyer2(0x2A, 0x43);
      break;
    case 0x0D: {                                 // lecture de 16 blocs : page lue en entier, puis envoyée d'un bloc
      lireParam(p, 2);                           // (le distributeur coupe la réponse au premier silence)
      uint16_t a = (p[0] << 8) | p[1];
      if (!porteuse) { envoyer2(0x1A, 0x60); break; }
      if (!carteOk) { envoyer2(0x2A, 0x43); break; }
      uint8_t pn = a >> 4;
      if ((a & 15) == 0 && pageEnCache(pn)) {     // page en cache : réponse immédiate, comme le module d'origine,
        envoyerPage(pagePtr(pn), pn + 1);         // et lecture de la suivante pendant l'envoi
        break;
      }
      uint8_t *page = tamponPage;                // tampon partagé avec le préchargement (pas de pile)
      bool ok = true;
      for (uint8_t i = 0; i < 16 && ok; i++) {
        ok = lireBloc8(a + i, page + i * 8);
        if (!ok) { selectionner(); ok = lireBloc8(a + i, page + i * 8); }   // 2e essai
      }
      if (ok && a == 0 && mifareVide(page) && preparerVierge()) { envoyer1(0x2B); envoyer(cache0, 128); break; }
      if (!ok) { envoyer2(0x4A, 0x01); break; }
      if (a == 0) { memcpy(cache0, page, 128); adopterUid(); envoyerPage(cache0, 1); break; }
      if ((a & 15) == 0 && memeUid()) {          // page lue sur la carte : gardée, puis envoyée avec anticipation
        rangerPage(pn, page);
        if (pageEnCache(pn)) { envoyerPage(pagePtr(pn), pn + 1); break; }
      }
      envoyer1(0x2B); envoyer(page, 128);
      break; }
    case 0xED:                                   // pointeur d'écriture au bloc 0
      pointeur = 0; delay(4); envoyerPtr(); break;
    case 0x8D:                                   // le pointeur AVANCE de n blocs (picodaemon 0x4023e0 : ED si besoin,
      lireParam(p, 2);                           // puis 8D (cible - pointeur) ; réponse 8B + nouveau pointeur)
      pointeur += (p[0] << 8) | p[1]; delay(5); envoyerPtr(); break;
    case 0xCD:                                   // écriture du bloc pointé, puis pointeur + 1
      lireParam(p, 8);
      if (!porteuse) { envoyer2(0x1A, 0x60); break; }
      if (carteOk && ecrireBloc8(pointeur, p)) {
        ecrireCache(pointeur, p);                // cache (pages 0-13) à jour
        if (pointeur < 16 && fmtMemeCarte()) memcpy(fmtEntete + pointeur * 8, p, 8);
        pointeur++; envoyerPtr();
      }
      else envoyer2(0x3A, 0x01);                 // [à vérifier] code d'échec d'écriture
      break;
    case 0x6D:                                   // picodaemon 0x402720 : 6D + masque (0003/000C/0030/00C0) avant
      lireParam(p, 2); delay(3);                 // de relire l'en-tête (codes jeu 47/4C) ; 2A/1A = erreur 8A/88
      envoyer1(0x0A); break;
    case 0xAD:                                   // picodaemon 0x404350 : AD + identifiant (4) [rôle inconnu]
      lireParam(p, 4); delay(3);
      envoyer1(0x0A); break;
    default:
      noterInconnue(c);
      envoyer2(0x2A, 0x00);                      // commande inconnue (comme le module sans porteuse)
  }
}


// ---------- test I2C logiciel sur les broches 2 et 3, dans les deux sens (diagnostic de câblage) ----------
static uint8_t bbSda, bbScl;
static void bbLow(uint8_t p) { digitalWrite(p, LOW); pinMode(p, OUTPUT); }
static void bbRel(uint8_t p) { pinMode(p, INPUT); }              // ligne relâchée : tirée à 1 par le module
static void bbDelay() { delayMicroseconds(10); }
static void bbStart() { bbRel(bbSda); bbRel(bbScl); bbDelay(); bbLow(bbSda); bbDelay(); bbLow(bbScl); bbDelay(); }
static void bbStop() { bbLow(bbSda); bbDelay(); bbRel(bbScl); bbDelay(); bbRel(bbSda); bbDelay(); }
static bool bbWrite(uint8_t b) {
  for (uint8_t i = 0; i < 8; i++) {
    if (b & 0x80) bbRel(bbSda); else bbLow(bbSda);
    bbDelay(); bbRel(bbScl); bbDelay(); bbLow(bbScl); b <<= 1;
  }
  bbRel(bbSda); bbDelay(); bbRel(bbScl); bbDelay();
  bool ack = !digitalRead(bbSda);
  bbLow(bbScl); bbDelay();
  return ack;
}
static void bbScan(uint8_t sda, uint8_t scl) {
  bbSda = sda; bbScl = scl;
  Serial.print(F("SDA=")); Serial.print(sda); Serial.print(F(" SCL=")); Serial.print(scl);
  Serial.print(F(" repos SDA=")); Serial.print(digitalRead(sda)); Serial.print(F(" SCL=")); Serial.print(digitalRead(scl));
  Serial.print(F(" :"));
  uint8_t n = 0;
  for (uint8_t a = 1; a < 127; a++) {
    bbStart();
    bool ack = bbWrite(a << 1);
    bbStop();
    if (ack) { Serial.print(F(" 0x")); Serial.print(a, HEX); n++; }
  }
  if (!n) Serial.print(F(" rien"));
  Serial.println();
}

// ---------- USB : graveur / lecteur de cartes ----------
static char ligne[48];
static uint8_t nl = 0;

static int hexval(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  c |= 0x20;
  return (c >= 'a' && c <= 'f') ? c - 'a' + 10 : -1;
}
static void hex8(const uint8_t *d, uint8_t n) {
  for (uint8_t i = 0; i < n; i++) { if (d[i] < 16) Serial.print('0'); Serial.print(d[i], HEX); }
}

static void commandeUSB() {
  ligne[nl] = 0;
  if (!strcmp(ligne, "uid")) {
    if (selectionner()) { Serial.print(F("UID ")); hex8(uid, uidLen); Serial.println(); }
    else Serial.println(F("ERR pas de carte"));
  } else if (!strcmp(ligne, "lire")) {
    if (!selectionner()) { Serial.println(F("ERR pas de carte")); return; }
    uint8_t d[8];
    for (uint16_t n = 0; n < 256; n++) {
      if (!lireBloc8(n, d)) { Serial.print(F("ERR bloc ")); Serial.println(n); return; }
      Serial.print(n); Serial.print(':'); hex8(d, 8); Serial.println();
    }
    Serial.println(F("OK"));
  } else if (!strncmp(ligne, "ecrire ", 7)) {
    invaliderCache();                            // le cache peut changer
    char *q;
    uint16_t n = strtoul(ligne + 7, &q, 10);
    while (*q == ' ') q++;
    uint8_t d[8];
    for (uint8_t i = 0; i < 8; i++) {
      int h = hexval(q[2 * i]), l = hexval(q[2 * i + 1]);
      if (h < 0 || l < 0) { Serial.println(F("ERR hexa")); return; }
      d[i] = h << 4 | l;
    }
    if (!carteOk) selectionner();
    Serial.println(ecrireBloc8(n, d) ? F("OK") : F("ERR ecriture"));
  } else if (!strncmp(ligne, "trace ", 6)) {
    trace = ligne[6] == '1'; Serial.println(F("OK"));
  } else if (!strcmp(ligne, "scan")) {
    uint8_t n = 0;
    for (uint8_t a = 1; a < 127; a++) {
      Wire.beginTransmission(a);
      if (Wire.endTransmission() == 0) { Serial.print(F("I2C 0x")); Serial.println(a, HEX); n++; }
    }
    Serial.print(n); Serial.println(F(" peripherique(s) I2C"));
  } else if (!strcmp(ligne, "scan2")) {
    TWCR = 0;                                 // libère les broches de l'I2C matériel
    pinMode(2, INPUT); pinMode(3, INPUT);
    bbScan(2, 3);                              // câblage normal
    bbScan(3, 2);                              // SDA et SCL croisés
    bbRel(2); bbRel(3);
    Wire.begin(); Wire.setWireTimeout(200000UL, true);
  } else if (!strncmp(ligne, "chrono ", 7)) {     // durée de lecture d'une page (comme la commande 0D)
    uint16_t a = atoi(ligne + 7);
    if (!carteOk) selectionner();
    uint32_t t0 = millis();
    bool ok = true;
    for (uint8_t i = 0; i < 16 && ok; i += 2) ok = lireMifare(blocMifare((a + i) / 2), tampon);
    uint32_t t1 = millis();
    Serial.print(F("page ")); Serial.print(a); Serial.print(ok ? F(" lue en ") : F(" ECHEC apres "));
    Serial.print(t1 - t0); Serial.println(F(" ms"));
  } else if (!strcmp(ligne, "reglage")) {
    // recherche de carte en continu : LED RX du Pro Micro allumée = carte détectée ; une touche pour arrêter
    Serial.println(F("reglage : LED allumee = carte vue (envoyer un caractere pour arreter)"));
    uint16_t vus = 0, essais = 0;
    while (!Serial.available()) {
      bool vu = nfc.readPassiveTargetID(PN532_MIFARE_ISO14443A, uid, &uidLen, 100);
      if (vu) RXLED1; else RXLED0;
      essais++; vus += vu;
      if (essais % 10 == 0) { Serial.print(vus * 10); Serial.println(F(" % de detections")); vus = 0; }
    }
    while (Serial.available()) Serial.read();
    RXLED0; carteOk = false; secteurAuth = -1; blocEnTampon = -1;
    Serial.println(F("OK"));
  } else if (!strcmp(ligne, "carte 1k") || !strcmp(ligne, "carte 4k")) {
    mode1k = ligne[6] == '1';
    EEPROM.update(EE_MODE, mode1k ? '1' : '4');
    blocEnTampon = -1;
    Serial.println(mode1k ? F("mode 1K (essais) : blocs 90-160 dans l'EEPROM") : F("mode 4K : tout sur la carte"));
  } else if (!strcmp(ligne, "carte")) {
    Serial.println(mode1k ? F("mode 1K (essais)") : F("mode 4K"));
  } else if (!strcmp(ligne, "init")) {
    uint32_t v = initPN532();
    if (v) { Serial.print(F("PN532 v")); Serial.print((v >> 16) & 0xFF); Serial.print('.'); Serial.println((v >> 8) & 0xFF); }
    else Serial.println(F("PN532 absent"));
  } else if (!strcmp(ligne, "version")) {
    uint32_t v = nfc.getFirmwareVersion();
    if (v) { Serial.print(F("PN532 v")); Serial.print((v >> 16) & 0xFF); Serial.print('.'); Serial.println((v >> 8) & 0xFF); }
    else Serial.println(F("PN532 absent"));
  } else if (!strcmp(ligne, "cache")) {              // état du cache des pages (et temps de réponse d'une page)
    Serial.print(F("carte vue ")); Serial.print(carteVue); Serial.print(F(" page0 ")); Serial.print(cache0Ok);
    Serial.println();
    for (uint8_t i = 0; i < NSLOTS; i++) { Serial.print(F(" emplacement ")); Serial.print(i); Serial.print(F(": page ")); Serial.print(slotPage[i]); }
    Serial.println();
  } else if (!strncmp(ligne, "vierge", 6)) {
    if (!strcmp(ligne, "vierge 0")) autoVierge = false;
    else if (!strcmp(ligne, "vierge 1")) autoVierge = true;
    else if (!strcmp(ligne, "vierge 1k")) { autoVierge = true; autoVierge1k = true; }
    Serial.print(F("Mifare vide -> carte ID8 vierge : "));
    Serial.println(!autoVierge ? F("non") : !mode1k ? F("oui") :
                   autoVierge1k ? F("oui, une fois (EEPROM du permis 1K remise a zero !)") : F("non en mode 1K (vierge 1k pour autoriser une fois)"));
  } else if (!strcmp(ligne, "inconnues") || !strcmp(ligne, "inconnues effacer")) {
    uint8_t n = EEPROM.read(EE_INC_N);
    if (n == 0xFF) n = 0;
    Serial.print(F("commandes inconnues recues :"));
    for (uint8_t i = 0; i < n && i < EE_INC_MAX; i++) { Serial.print(' '); Serial.print(EEPROM.read(EE_INC + i), HEX); }
    Serial.println(n ? "" : " aucune");
    if (ligne[9]) { EEPROM.update(EE_INC_N, 0); Serial.println(F("journal efface")); }
  } else if (nl) {
    Serial.println(F("? reglage | carte [1k|4k] | scan | init | chrono N | version | uid | lire | ecrire NNN HEX16 | trace 0/1 | inconnues [effacer] | vierge [0|1|1k]"));
  }
}

void setup() {
  Serial.begin(115200);
  mode1k = EEPROM.read(EE_MODE) == '1';
  Serial1.begin(18750, SERIAL_8E1);
  pinMode(0, INPUT_PULLUP);           // RX1 au repos à l'état haut si rien n'est branché (évite le bruit)
  uint32_t t0 = millis();
  while (!Serial && millis() - t0 < 3000) {}
  if (Serial) Serial.println(F("emulateur RF ID8 : demarrage"));
  Wire.begin();
  Wire.setWireTimeout(200000UL, true);  // 200 ms : un bus I2C bloqué ne fige plus le programme
  delay(100);                         // laisser le PN532 démarrer
  uint32_t v = initPN532();
  if (Serial) {
    if (v) { Serial.print(F("PN532 v")); Serial.print((v >> 16) & 0xFF); Serial.print('.'); Serial.println((v >> 8) & 0xFF); }
    else Serial.println(F("PN532 absent : verifier le cablage et les interrupteurs (I2C)"));
    Serial.println(mode1k ? F("mode 1K (essais)") : F("mode 4K"));
  }
}

void loop() {
  if (Serial1.available()) {
    uint8_t c = Serial1.read();
    if (c == 0x00) { dernierOctet = millis(); return; }   // octet de bourrage isolé : jamais une commande, pas de réponse
    uint16_t ptrAvant = pointeur;
    uint32_t t0 = millis();
    repN = 0; repTotal = 0; anticipePage = -1;
    traiterCommande(c);
    dernierOctet = millis();
    if (trace && Serial) {                       // une ligne par commande : cmd, réponse, durée, pointeur
      Serial.print(c, HEX); Serial.print(F(" -> "));
      for (uint8_t i = 0; i < repN; i++) { if (repOct[i] < 16) Serial.print('0'); Serial.print(repOct[i], HEX); Serial.print(' '); }
      if (repTotal > repN) { Serial.print(F("(")); Serial.print(repTotal); Serial.print(F(" o) ")); }
      Serial.print(dernierOctet - t0); Serial.print(F(" ms"));
      if (c == 0xCD || c == 0x8D || c == 0xED) { Serial.print(F(" ptr ")); Serial.print(ptrAvant); Serial.print(F("->")); Serial.print(pointeur); }
      if (anticipePage >= 0) { Serial.print(F(" anticipe p")); Serial.print(anticipePage); Serial.print(anticipeOk ? F(" ok ") : F(" ECHEC ")); Serial.print(anticipeMs); Serial.print(F(" ms")); }
      Serial.println();
    }
  } else prechargerSiInactif();
  while (Serial.available()) {
    char ch = Serial.read();
    if (ch == '\n' || ch == '\r') { commandeUSB(); nl = 0; }
    else if (nl < sizeof(ligne) - 1) ligne[nl++] = ch;
  }
}
