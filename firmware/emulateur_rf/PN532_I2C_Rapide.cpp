// Dérivé de PN532_I2C (bibliothèque Elechouse/Seeed PN532), sous licence BSD :
//   Copyright (c) 2012, Adafruit Industries
//   Copyright (c) 2013, Seeed Technology Inc.
// Modifications pour l'émulateur sous la même licence (voir LICENSE-BSD-PN532 à la racine du dépôt).
#include "PN532_I2C_Rapide.h"
#include "Arduino.h"

#define PN532_I2C_ADDRESS (0x48 >> 1)
#define TAMPON_WIRE 32

// Interroge le PN532 (n octets) jusqu'à ce que l'octet d'état indique « prêt ». Les n octets sont alors dans Wire.
bool PN532_I2C_Rapide::attendrePret(uint8_t n, uint16_t timeoutMs) {
  uint32_t t0 = millis();
  while (true) {
    if (_wire->requestFrom((uint8_t)PN532_I2C_ADDRESS, n) && (_wire->read() & 1)) return true;
    while (_wire->available()) _wire->read();
    if (timeoutMs && millis() - t0 > timeoutMs) return false;
    delayMicroseconds(250);
  }
}

int8_t PN532_I2C_Rapide::writeCommand(const uint8_t *header, uint8_t hlen, const uint8_t *body, uint8_t blen) {
  command = header[0];
  _wire->beginTransmission(PN532_I2C_ADDRESS);
  _wire->write(PN532_PREAMBLE);
  _wire->write(PN532_STARTCODE1);
  _wire->write(PN532_STARTCODE2);
  uint8_t length = hlen + blen + 1;
  _wire->write(length);
  _wire->write(~length + 1);
  _wire->write(PN532_HOSTTOPN532);
  uint8_t sum = PN532_HOSTTOPN532;
  for (uint8_t i = 0; i < hlen; i++) { if (!_wire->write(header[i])) return PN532_INVALID_FRAME; sum += header[i]; }
  for (uint8_t i = 0; i < blen; i++) { if (!_wire->write(body[i])) return PN532_INVALID_FRAME; sum += body[i]; }
  _wire->write(~sum + 1);
  _wire->write(PN532_POSTAMBLE);
  _wire->endTransmission();

  // trame ACK : [état] 00 00 FF 00 FF 00
  if (!attendrePret(7, PN532_ACK_WAIT_TIME)) return PN532_TIMEOUT;
  const uint8_t ACK[] = {0, 0, 0xFF, 0, 0xFF, 0};
  for (uint8_t i = 0; i < 6; i++) if (_wire->read() != ACK[i]) { while (_wire->available()) _wire->read(); return PN532_INVALID_ACK; }
  return 0;
}

// [état] 00 00 FF LEN LCS D5 CMD+1 données... DCS 00  -> lue d'un bloc (len + 10 octets au plus, 32 maximum)
int16_t PN532_I2C_Rapide::readResponse(uint8_t buf[], uint8_t len, uint16_t timeout) {
  uint8_t n = len + 10;
  if (n > TAMPON_WIRE) n = TAMPON_WIRE;
  if (!attendrePret(n, timeout)) return -1;
  int16_t r = PN532_INVALID_FRAME;
  if (_wire->read() == 0x00 && _wire->read() == 0x00 && _wire->read() == 0xFF) {
    uint8_t length = _wire->read();
    if ((uint8_t)(length + _wire->read()) == 0) {
      uint8_t cmd = command + 1;
      if (_wire->read() == PN532_PN532TOHOST && _wire->read() == cmd) {
        length -= 2;
        if (length > len) r = PN532_NO_SPACE;
        else if (length + 10 > n) r = PN532_INVALID_FRAME;      // trame plus longue que la lecture (non utilisé ici)
        else {
          uint8_t sum = PN532_PN532TOHOST + cmd;
          for (uint8_t i = 0; i < length; i++) { buf[i] = _wire->read(); sum += buf[i]; }
          r = ((uint8_t)(sum + _wire->read()) == 0) ? length : PN532_INVALID_FRAME;
        }
      }
    }
  }
  while (_wire->available()) _wire->read();
  return r;
}
