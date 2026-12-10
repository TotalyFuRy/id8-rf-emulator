#!/usr/bin/env python3
"""Grave ou lit un permis ID8 (2048 octets) sur une carte Mifare 4K posée sur le PN532 de l'émulateur.

  graveur.py /dev/ttyACM0 lire  sortie.bin
  graveur.py /dev/ttyACM0 graver entree.bin [--uid]   écrit les 256 blocs puis relit et compare

--uid : remplace l'identifiant de l'en-tête (octets 4 à 7) par celui de la Mifare, pour que
        l'en-tête reste cohérent avec la carte (picodaemon calcule le mot de passe à partir de cet identifiant).
"""
import sys, time, serial


def ouvrir(port):
    s = serial.Serial(port, 115200, timeout=0.5, write_timeout=10)
    time.sleep(1.5)
    s.reset_input_buffer()
    return s


def commande(s, ligne, fin=(b'OK', b'ERR', b'UID'), delai=60):
    """envoie une commande et lit les lignes jusqu'à une ligne finale (OK, ERR..., UID...)"""
    s.write(ligne.encode() + b'\n')
    out = []
    t0 = time.time()
    while time.time() - t0 < delai:
        l = s.readline()
        if not l:
            continue
        out.append(l)
        if any(l.startswith(f) for f in fin):
            break
    return b''.join(out).decode(errors='replace')


def uid(s):
    r = commande(s, 'uid')
    if 'UID' not in r:
        raise SystemExit('pas de carte sur le PN532')
    return bytes.fromhex(r.split('UID')[1].split()[0])


def lire(s):
    uid(s)
    r = commande(s, 'lire', delai=120)
    if 'ERR' in r:
        raise SystemExit('lecture : ' + r.strip().splitlines()[-1])
    d = bytearray(2048)
    for l in r.splitlines():
        if ':' in l:
            n, h = l.split(':', 1)
            d[int(n) * 8:int(n) * 8 + 8] = bytes.fromhex(h.strip())
    return bytes(d)


def graver(s, data, avec_uid):
    u = uid(s)
    print('carte Mifare, UID', u.hex())
    data = bytearray(data)
    if avec_uid:
        if len(u) != 4:
            raise SystemExit('UID de 7 octets : --uid impossible')
        data[4:8] = u
    for n in range(256):
        r = commande(s, f'ecrire {n} {data[n*8:n*8+8].hex()}')
        if 'OK' not in r:
            raise SystemExit(f'bloc {n} : {r.strip()}')
        if n % 32 == 31:
            print(f'  {n + 1}/256 blocs écrits')
    relu = lire(s)
    if relu != bytes(data):
        diff = [n for n in range(256) if relu[n*8:n*8+8] != data[n*8:n*8+8]]
        raise SystemExit(f'RELECTURE : {len(diff)} blocs différents, premiers : {diff[:10]}')
    print('RELECTURE : identique, permis gravé')


def main():
    a = [x for x in sys.argv[1:] if not x.startswith('--')]
    if len(a) < 3:
        print(__doc__); return
    s = ouvrir(a[0])
    if a[1] == 'lire':
        open(a[2], 'wb').write(lire(s)); print('écrit', a[2])
    elif a[1] == 'graver':
        d = open(a[2], 'rb').read()
        if len(d) < 2048:
            raise SystemExit('fichier trop court (2048 octets attendus)')
        graver(s, d[:2048], '--uid' in sys.argv)


if __name__ == '__main__':
    main()
