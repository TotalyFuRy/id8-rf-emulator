#!/usr/bin/env python3
"""Efface les permis ID8 gravés sur des Mifare Classic 4K avec un lecteur ACR122U (PC/SC) :
remet à zéro les 128 blocs Mifare du permis (état d'usine). L'émulateur reformate ensuite la carte
en carte ID8 vierge tout seul, à sa première lecture.

  python3 effacer_acr122.py        pose les cartes une par une sur l'ACR122, Ctrl+C pour arrêter

Les secteurs de contrôle (clés) et le bloc 0 du fabricant ne sont pas touchés. Clé A d'usine FF x 6.
"""
import sys, time
from smartcard.System import readers
from smartcard.Exceptions import NoCardException, CardConnectionException


def bloc_mifare(i):                      # même correspondance que le firmware (blocMifare)
    if i < 93:
        s = 1 + i // 3
        return s * 4 + i % 3
    j = i - 93
    s = 32 + j // 15
    return 128 + (s - 32) * 16 + j % 15


def secteur(b):
    return b // 4 if b < 128 else 32 + (b - 128) // 16


class Carte:
    def __init__(self, cnx):
        self.c = cnx
        self.auth = None

    def apdu(self, a):
        r, sw1, sw2 = self.c.transmit(a)
        return r, (sw1 << 8) | sw2

    def uid(self):
        r, sw = self.apdu([0xFF, 0xCA, 0x00, 0x00, 0x00])
        return bytes(r) if sw == 0x9000 else None

    def charger_cle(self):
        _, sw = self.apdu([0xFF, 0x82, 0x00, 0x00, 0x06] + [0xFF] * 6)
        return sw == 0x9000

    def authentifier(self, b):
        s = secteur(b)
        if self.auth == s:
            return True
        _, sw = self.apdu([0xFF, 0x86, 0x00, 0x00, 0x05, 0x01, 0x00, b, 0x60, 0x00])
        self.auth = s if sw == 0x9000 else None
        return self.auth is not None

    def lire(self, b):
        if not self.authentifier(b):
            return None
        r, sw = self.apdu([0xFF, 0xB0, 0x00, b, 0x10])
        return bytes(r) if sw == 0x9000 and len(r) == 16 else None

    def ecrire(self, b, d):
        if not self.authentifier(b):
            return False
        _, sw = self.apdu([0xFF, 0xD6, 0x00, b, 0x10] + list(d))
        return sw == 0x9000


def effacer(cnx):
    atr = bytes(cnx.getATR())
    carte = Carte(cnx)
    u = carte.uid()
    nom = {b'\x00\x01': '1K', b'\x00\x02': '4K'}.get(atr[13:15], '?') if len(atr) > 14 else '?'
    print(f'carte UID {u.hex().upper() if u else "?"} (Mifare {nom})', flush=True)
    if nom != '4K':
        print('  pas une Mifare 4K : ignorée', flush=True)
        return False
    if not carte.charger_cle():
        print('  ERREUR : chargement de la clé', flush=True)
        return False
    zero = bytes(16)
    ecrits = 0
    for i in range(128):
        b = bloc_mifare(i)
        d = carte.lire(b)
        if d is None:
            print(f'  ERREUR : lecture du bloc {b} (clé différente ?)', flush=True)
            return False
        if d == zero:
            continue
        for essai in range(3):
            if carte.ecrire(b, zero) and carte.lire(b) == zero:
                ecrits += 1
                break
            carte.auth = None
        else:
            print(f'  ERREUR : écriture du bloc {b}', flush=True)
            return False
    print(f'  effacée : {ecrits} blocs remis à zéro, relecture OK. Retire-la et pose la suivante.', flush=True)
    return True


def main():
    lecteurs = [r for r in readers() if 'ACR122' in str(r)]
    if not lecteurs:
        sys.exit('ACR122 introuvable')
    lecteur = lecteurs[0]
    print(f'lecteur : {lecteur}. Pose une carte (Ctrl+C pour arrêter).', flush=True)
    faites = set()
    while True:
        cnx = lecteur.createConnection()
        try:
            cnx.connect()
        except (NoCardException, CardConnectionException):
            time.sleep(0.3)
            continue
        try:
            u = Carte(cnx).uid()
            if u and u not in faites and effacer(cnx):
                faites.add(u)
                print(f'  total : {len(faites)} carte(s) effacée(s)', flush=True)
        except CardConnectionException as e:
            print(f'  carte retirée trop tôt ({e}) : repose-la', flush=True)
        finally:
            try:
                cnx.disconnect()
            except Exception:
                pass
        time.sleep(0.5)


if __name__ == '__main__':
    try:
        main()
    except KeyboardInterrupt:
        print()
