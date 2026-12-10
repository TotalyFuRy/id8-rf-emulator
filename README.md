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
| Alimentation **USB 5 V** | voir « Alimentation » |

## Câblage

Retirer le module RF d'origine et se brancher à sa place sur **CN101** (7 broches, comptées depuis la masse) :

| CN101 | Signal | Pro Micro |
|---|---|---|
| 1 | masse | GND |
| 2 | distributeur → module | RX1 (broche 0) |
| 3 | module → distributeur | TX0 (broche 1) |
| 4, 5, 6 | non utilisées | non connectées |
| 7 | +5 V | voir « Alimentation » |

PN532 : VCC → 5 V (VCC), GND → GND, SDA → broche 2, SCL → broche 3.

Placer l'antenne du PN532 à l'emplacement de l'antenne d'origine, en face de la position de lecture de la carte, avec la ferrite derrière. `outils/detection.py` aide à la positionner.

### Alimentation

Sur le lecteur testé, le +5 V de CN101 s'effondrait sous la charge du PN532. Ça vient peut-être d'un défaut de ce lecteur. La solution qui marche : **alimenter le Pro Micro par son port USB** (chargeur ou port USB de la borne), avec la masse commune par CN101, et la broche 7 non connectée. Ne pas brancher le +5 V de CN101 et l'USB en même temps.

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

## Licence

- Code de l'émulateur et outils : licence MIT ([LICENSE](LICENSE)).
- `PN532_I2C_Rapide.*` est dérivé de la bibliothèque PN532 d'Elechouse/Seeed, sous licence BSD ([LICENSE-BSD-PN532](LICENSE-BSD-PN532)).

Projet indépendant, sans lien avec SEGA. « Initial D » est une marque de ses détenteurs. Le dépôt ne contient aucun fichier du jeu ni aucune donnée de carte.
