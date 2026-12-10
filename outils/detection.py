#!/usr/bin/env python3
"""Affiche en direct si le PN532 de l'émulateur voit une carte (pour placer l'antenne).

  python3 detection.py [/dev/ttyACM0]        Ctrl+C pour arrêter
"""
import sys, time, serial

port = sys.argv[1] if len(sys.argv) > 1 else '/dev/ttyACM0'
s = serial.Serial(port, 115200, timeout=0.3, write_timeout=5)
time.sleep(1.5)
s.write(b'x\n')                      # sort d'un éventuel mode « reglage »
time.sleep(0.5)
s.reset_input_buffer()
historique = ''
try:
    while True:
        s.write(b'uid\n')
        r = b''
        t0 = time.time()
        while time.time() - t0 < 2 and not r.endswith(b'\n'):
            r += s.read(100)
        vu = b'UID' in r
        historique = (historique + ('█' if vu else '·'))[-40:]
        taux = 100 * historique.count('█') // len(historique)
        etat = 'CARTE VUE  ' + r.decode(errors='replace').strip() if vu else 'pas de carte'
        print(f'\r{historique:<40} {taux:3d} %  {etat:<30}', end='', flush=True)
except KeyboardInterrupt:
    print()
