// Dérivé de PN532_I2C (bibliothèque Elechouse/Seeed PN532), sous licence BSD :
//   Copyright (c) 2012, Adafruit Industries
//   Copyright (c) 2013, Seeed Technology Inc.
// Modifications pour l'émulateur sous la même licence (voir LICENSE-BSD-PN532 à la racine du dépôt).
// Interface I2C rapide pour le PN532 (bibliothèque Elechouse), propre à l'émulateur.
// Différences avec PN532_I2C d'origine :
//  - la réponse est lue en une seule transaction (taille connue d'avance, <= 32 octets = tampon Wire de l'AVR),
//    au lieu de lire la longueur, envoyer une trame NACK et relire toute la trame renvoyée par le PN532 ;
//  - l'attente du PN532 se fait par tranches de 0,25 ms au lieu de 1 ms.
#ifndef PN532_I2C_RAPIDE_H
#define PN532_I2C_RAPIDE_H

#include <Arduino.h>
#include <Wire.h>
#include "PN532Interface.h"

class PN532_I2C_Rapide : public PN532Interface {
public:
  PN532_I2C_Rapide(TwoWire &wire) : _wire(&wire), command(0) {}
  void begin() { _wire->begin(); }
  void wakeup() { delay(500); }
  virtual int8_t writeCommand(const uint8_t *header, uint8_t hlen, const uint8_t *body = 0, uint8_t blen = 0);
  int16_t readResponse(uint8_t buf[], uint8_t len, uint16_t timeout);

private:
  TwoWire *_wire;
  uint8_t command;
  bool attendrePret(uint8_t n, uint16_t timeoutMs);
};

#endif
