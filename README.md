# id8-rf-emulator

Émulateur du **module RF du lecteur de cartes (permis) d'Initial D Arcade Stage 8 Infinity** (borne RingEdge), avec un **Arduino Pro Micro** et un lecteur **PN532**. Le permis est stocké sur une carte **Mifare Classic 4K** ordinaire.

> **English summary.** Drop-in replacement for the RF board (M21-R0 / MDK 332V-0) inside the Initial D 8 card reader/dispenser. A Pro Micro (ATmega32U4, 5 V) talks the module's UART protocol (18750 baud 8E1) on connector CN101, and stores the 2048-byte license on a Mifare Classic 4K card through a PN532 (I2C). Tested in game: new license issue, card reads and saves after races. Comments and docs are in French; the protocol is summarised in [docs/PROTOCOLE.md](docs/PROTOCOLE.md).

Les cartes d'origine utilisent une puce à protocole propriétaire, illisible par un PN532 : l'émulateur ne les lit pas. Il remplace le module RF pour qu'un lecteur dont le module est en panne refonctionne avec des cartes Mifare.

## Ce qui fonctionne (testé sur une borne)

- Routine de réglage RFID du distributeur (`D2`).
- Lecture du permis par le jeu, et sauvegarde après chaque course.
- **Création d'un permis en jeu** : une Mifare 4K d'usine qui sort du stocker est formatée automatiquement en carte ID8 vierge, puis le jeu y écrit le nouveau permis.
- Temps de réponse proches du module d'origine : cache de pages en RAM et lecture anticipée de la page suivante.

Pas encore testé : l'impression sur des cartes thermiques réinscriptibles. L'impression est faite par le distributeur et ne dépend pas de l'émulateur, mais la surface de la carte doit réagir à la tête thermique.

## Matériel

| Élément | Remarque |
|---|---|
| Arduino **Pro Micro** ATmega32U4, **5 V / 16 MHz** | ou Leonardo ; la liaison avec le distributeur est en 5 V |
| Module **PN532** en I2C (testé : HW-147) | interrupteurs en mode I2C ; sur le HW-147 testé, la position est l'inverse de la sérigraphie |
| Cartes **Mifare Classic 4K** (S70, ou clones FM11RF32) | une 1K est trop petite pour le permis (voir plus bas) |
| Feuille de **ferrite** | entre l'antenne du PN532 et la pièce métallique du capot du lecteur, sinon aucune carte n'est détectée |
| Câble USB | seulement pour flasher et déboguer : en fonctionnement, l'émulateur est alimenté par CN101 |

## Câblage

Retirer le module RF d'origine et se brancher à sa place sur **CN101** (7 broches, comptées depuis la masse) :

| CN101 | Signal | Pro Micro |
|---|---|---|
| 1 | masse | GND |
| 2 | distributeur → module | RX1 (broche 0) |
| 3 | module → distributeur | TX0 (broche 1) |
| 4, 5, 6 | non utilisées | non connectées |
| 7 | +5 V | VCC (voir « Alimentation ») |

PN532 : VCC → 5 V (VCC), GND → GND, SDA → broche 2, SCL → broche 3.

![Émulateur monté dans le lecteur : PN532 HW-147 à la place de l'antenne d'origine, Pro Micro branché sur CN101](docs/montage.jpg)

*Le PN532 (HW-147) est placé à l'emplacement de l'antenne d'origine, sous le trajet de la carte, avec de la ferrite pour l'isoler du métal du lecteur. Le Pro Micro, à droite, est branché sur CN101. Sur la photo, il est aussi relié en USB (câble blanc) pour le débogage.*

Placer l'antenne du PN532 à l'emplacement de l'antenne d'origine, en face de la position de lecture de la carte, avec la ferrite derrière. `outils/detection.py` aide à la positionner.

### Alimentation

L'émulateur est **alimenté par le +5 V de CN101** (broche 7), comme le module d'origine : aucune alimentation externe n'est nécessaire.

L'USB ne sert qu'à flasher le firmware et à suivre la trace (moniteur série). Pendant le débogage, le Pro Micro reçoit alors deux alimentations 5 V en même temps : pour une session longue, il est plus prudent de débrancher la broche 7.

Lors des premiers essais, le +5 V de CN101 semblait s'effondrer sous la charge du PN532, d'où une alimentation provisoire par l'USB. Ce n'est plus le cas avec le montage actuel. Si le PN532 ne répond pas ou si les cartes ne sont pas détectées, mesurer la tension sur CN101 pendant une lecture.

## Compilation et flash

Bibliothèque requise : **Elechouse PN532** (<https://github.com/elechouse/PN532>). Copier les dossiers `PN532` et `PN532_I2C` dans `~/Arduino/libraries`. La bibliothèque Adafruit PN532 ne convient pas : le PN532 ne répondait pas aux commandes, car elle ne gère pas son réveil en I2C.

```sh
arduino-cli compile --fqbn arduino:avr:leonardo firmware/emulateur_rf
arduino-cli upload  --fqbn arduino:avr:leonardo -p /dev/ttyACM0 firmware/emulateur_rf
```

Le firmware compilé (`emulateur_rf.hex`) est aussi produit à chaque modification par GitHub Actions (onglet *Actions*, et pages *Releases* pour les versions `v*`). Pour le flasher sans l'IDE : appuyer deux fois sur reset (ou ouvrir le port à 1200 bauds), puis
`avrdude -p atmega32u4 -c avr109 -P /dev/ttyACM0 -b 57600 -U flash:w:emulateur_rf.hex:i` sur le port du chargeur.

Sous Linux, **ModemManager** peut occuper le port du chargeur de démarrage pendant le flash. Si l'envoi échoue, arrêtez-le le temps du flash : `sudo systemctl stop ModemManager`.

Ne pas flasher pendant que le jeu tourne : le module ne répond plus pendant quelques secondes et le jeu peut passer en erreur de carte (5103, 5123). Il faut alors redémarrer la borne.

## Commandes USB (moniteur série, 115 200 bauds)

| Commande | Effet |
|---|---|
| `version` | version du firmware du PN532 |
| `uid` | identifiant de la carte posée sur le PN532 |
| `lire` | lit les 256 blocs du permis |
| `ecrire NNN HEX16` | écrit le bloc NNN (8 octets en hexadécimal), avec relecture de contrôle |
| `carte 4k` / `carte 1k` / `carte` | choisit ou affiche le mode de stockage (4K par défaut) |
| `vierge 0` / `vierge 1` / `vierge 1k` | formatage automatique des cartes vierges : désactivé / activé / autorisé une fois en mode 1K |
| `cache` | état du cache des pages |
| `trace 1` / `trace 0` | affiche chaque commande du distributeur, la réponse, la durée et le pointeur d'écriture |
| `inconnues [effacer]` | commandes inconnues reçues du distributeur (gardées dans l'EEPROM) |
| `init`, `scan`, `chrono N`, `reglage` | diagnostic |

## Outils (`outils/`, Python 3 + pyserial)

- `graveur.py PORT lire fichier.bin` : sauvegarde le permis d'une carte posée sur le PN532 (2048 octets).
- `graveur.py PORT graver fichier.bin [--uid]` : grave un permis sur une carte, puis le relit et le compare. `--uid` remplace l'identifiant de l'en-tête par l'UID de la Mifare.
- `detection.py [PORT]` : affiche en direct si le PN532 voit une carte, pour positionner l'antenne.
- `effacer_acr122.py` : remet des Mifare 4K à zéro avec un lecteur **ACR122U** (pyscard + pcscd), pour les réutiliser comme cartes vierges. Seuls les blocs du permis sont effacés, pas les clés.

## Cartes

- **Mifare 4K** : le permis (256 blocs de 8 octets) est rangé dans 128 blocs de données Mifare, secteurs 1 à 34, avec la clé A d'usine (`FF FF FF FF FF FF`).
- **Carte neuve** : une Mifare d'usine, dont l'en-tête est entièrement à zéro, est formatée automatiquement en carte ID8 vierge dès qu'elle passe devant l'antenne. Le jeu propose alors d'émettre un permis. Le numéro de carte vient de l'UID (23 bits).
- **Mode 1K** (dépannage) : une 1K ne contient que les blocs 0 à 89. Les blocs 90 à 160 sont alors gardés dans l'EEPROM du Pro Micro, ce qui limite l'utilisation à **un seul permis**.
- **Stocker** : sur la borne testée, une pile trop haute de ces cartes faisait patiner le galet et coinçait les cartes en route. Avec moins de cartes, tout passe.
- Le **code d'accès D.NET** imprimé au dos des cartes d'origine n'est pas stocké dans la carte. Il ne peut pas être recréé.

## Fonctionnement

Le protocole entre le distributeur et le module RF, les délais attendus et le format du permis sont décrits dans [docs/PROTOCOLE.md](docs/PROTOCOLE.md).

## Protocole PC ↔ distributeur de cartes

Sur la borne, le pilote `picodaemon.exe` dialogue avec le distributeur sur **COM2**. Le jeu passe par lui, via une mémoire partagée. On peut aussi piloter le distributeur directement depuis un PC, avec un adaptateur USB-série RS-232. Cette partie ne dépend pas de l'émulateur. Les points marqués *(probable)* sont déduits du pilote, mais n'ont pas été vérifiés sur le matériel.

### Liaison

**38 400 bauds, 8N1**, sans contrôle de flux. Le lecteur met quelques secondes à répondre après sa mise sous tension. Laisser environ 1 s entre deux commandes.

### Trame PC → distributeur

```
02  LEN  CMD  00 00 00  [DONNÉES × n]  03  BCC
```

- `LEN` = n + 6 (de `CMD` à `BCC` inclus) ;
- `BCC` = XOR de tous les octets de `LEN` à `03` inclus ;
- les trois `00` sont toujours nuls.

```python
def trame(cmd: int, donnees: bytes = b"") -> bytes:
    corps = bytes([len(donnees) + 6, cmd, 0, 0, 0]) + donnees + b"\x03"
    bcc = 0
    for b in corps:
        bcc ^= b
    return b"\x02" + corps + bytes([bcc])

# trame(0x20)                == 02 06 20 00 00 00 03 25
# trame(0xD1, b"\x0d\x00\x00") == 02 09 D1 00 00 00 0D 00 00 03 D6
```

### Échange

1. Le PC envoie la trame.
2. Le distributeur répond `06` (ACK) en moins de 1,2 s. Sans ACK, le PC renvoie la trame (3 essais au total).
3. Le PC envoie `05` (ENQ) pour réclamer la réponse.
4. Le distributeur répond `02 LEN [LEN octets]`. Les `LEN` octets se terminent par `03 BCC`, où `BCC` est le XOR de `LEN` et des octets qui suivent jusqu'à `03` inclus.
5. Si la réponse indique « occupé » (`RPS2 '0'`, `RPS3 '3'`), le PC attend 100 ms et renvoie `05`. Une opération mécanique peut rester occupée jusqu'à 90 s.

### Réponse

| Octet | Contenu |
|---|---|
| 0 | écho de la commande *(probable)* |
| 1 | `RPS1` : capteurs (voir plus bas) |
| 2 | `RPS2` : état (caractère ASCII) |
| 3 | `RPS3` : sous-état (caractère ASCII) |
| 4… | données éventuelles |

| `RPS2` `RPS3` | Sens |
|---|---|
| `'0'` `'0'` | succès |
| `'0'` `'3'` | occupé : renvoyer `05` |
| `'0'` `'4'` | en attente (après `33` : attend que la carte soit insérée) |
| `'0'` `'2'` | paramètre refusé, ou opération impossible dans l'état actuel |
| `'3'` | erreur mécanique (bourrage, carte coincée) |
| `'5'`, `` '`' ``, `'b'` | autres erreurs, sens précis inconnu |
| `'a'` | pas de réponse du module RF (sur `D1` et `D2`) |

Bits de `RPS1` (1 = capteur actif), d'après le menu de test du jeu :

| 0x01 | 0x02 | 0x04 | 0x08 | 0x10 | 0x20 | 0x40 | 0x80 |
|---|---|---|---|---|---|---|---|
| PT1 (entrée) | PT3 (intérieur) | PT4 | PT5 | PT6 | DISPENSER (cartes dans le stock) | SHUTTER1 (trappe fermée) | SHUTTER2 (trappe ouverte) |

Valeurs courantes : `80` trappe ouverte, vide ; `81` carte à la sortie ; `43` carte en position de lecture, trappe fermée ; `42` carte sous la tête d'impression ; `A0` stock chargé, lecteur vide.

### Commandes

| CMD | Données (ASCII sauf `D1`) | Rôle |
|---|---|---|
| `F0` | — | version (`"AP:H5484-0116,OS:H5483-0116"`) |
| `20` | — | état (`RPS` seuls) ; picodaemon l'envoie toutes les 4 s environ |
| `10` | `'0'` / `'1'` | initialisation de l'unité ; `'1'` utilisé par le jeu (avec l'imprimante *(probable)*). Pousse vers la sortie une carte restée dans le trajet |
| `D0` | `'1'` / `'0'` | ouvrir / fermer la trappe |
| `33` | `"200"` | prendre une carte par la trappe : `'4'` (attend la carte), `'3'` (avale), puis `'0'` |
| `B0` | `'1'` | sortir une carte neuve du stock vers la position de lecture |
| `80` | — | éjecter la carte (ouvrir la trappe avant avec `D0 '1'`) |
| `40` | — | annulation *(probable)* |
| `A0` / `A1` | — / `'0'` | nettoyage *(probable)* / inconnu |
| `D2` | `'1'` / `'0'` | routine de réglage RFID ; `'1'` si une carte vient d'être chargée |
| `D1` | octets bruts | **passerelle vers le module RF** : les données sont envoyées telles quelles au module ([docs/PROTOCOLE.md](docs/PROTOCOLE.md)). Dans la réponse, l'octet de données 0 donne la longueur, et les suivants sont la réponse du module |
| `78` | `"<00000"` | réglages d'impression (le jeu envoie toujours `"<00000"`) |
| `7B` | en-tête de 12 octets + image | impression (voir plus bas) |

### Séquences types

- **Démarrage (picodaemon)** : `10 '0'`, puis `D0 '0'`.
- **Prendre une carte par la trappe** : `D0 '1'`, puis `33 "200"` répété tant que la réponse est `'4'` ou `'3'`, puis `D0 '0'`. `RPS1` passe à `43`.
- **Sortir une carte du stock** : `B0 '1'`, attendre la fin de « occupé ».
- **Lire le permis** : `D2 '1'`, puis par `D1` : `F7`, `48`, `28`, `4D` (identifiant), `2D` + identifiant + mot de passe, puis `0D` + numéro de bloc (0, 16, 32… 240) pour chacune des 16 pages de 128 octets.
- **Écrire** : par `D1` : `ED`, `8D` + écart jusqu'au bloc visé, puis `CD` + 8 octets par bloc (le pointeur avance tout seul).
- **Éjecter** : `D0 '1'`, puis `80`. `RPS1` passe à `81`, puis à `80` quand la carte est retirée.

### Impression (`7B`)

- **Image** : 400 points × 556 lignes, 1 bit par point, 50 octets par ligne, bit de poids fort à gauche. Un bit à 1 donne un point noir.
- **Découpage** : l'image est envoyée en paquets de 236 octets au plus, chacun dans une trame `7B`.
- **Chaque paquet** commence par un en-tête de 12 octets : `'1'` s'il reste des paquets ou `'0'` pour le dernier, `'0'` (effacer puis imprimer *(probable)*), largeur et hauteur (2 octets chacune, gros-boutiste), x et y de départ (2 + 2), numéro du paquet (à partir de 1), nombre de paquets.
- **Accusés** : chaque paquet n'attend que l'ACK `06`. La réponse (`05`) n'est demandée qu'après le dernier.
- **Image entière** : 118 paquets.
- **Effacement** : imprimer une image entièrement à zéro efface la carte.
- **Position de la carte** : elle doit être sous la tête (`RPS1` `42`). Si elle est encore à l'entrée (`43`), la première impression l'y amène.
- **Alimentation** : la tête thermique peut demander plus de 3 A en pointe, et une alimentation trop faible donne des aplats pâles.

## Licence

- Code de l'émulateur et outils : licence MIT ([LICENSE](LICENSE)).
- `PN532_I2C_Rapide.*` est dérivé de la bibliothèque PN532 d'Elechouse/Seeed, sous licence BSD ([LICENSE-BSD-PN532](LICENSE-BSD-PN532)).

Projet indépendant, sans lien avec SEGA. « Initial D » est une marque de ses détenteurs. Le dépôt ne contient aucun fichier du jeu ni aucune donnée de carte.
