# Protocole du module RF du lecteur de cartes Initial D 8

Relevé fait à l'oscilloscope sur un lecteur fonctionnel, et complété par l'analyse du pilote du lecteur (picodaemon) et des essais en jeu. Les adresses citées dans les commentaires du firmware renvoient à ce pilote.

## 1. Architecture

```
jeu ──(mémoire partagée)── picodaemon ──(COM, trames D1/D2)── distributeur ──(CN101, UART)── module RF ── carte
```

Le microcontrôleur du distributeur relaie les données des commandes série `D1` au module RF, octet par octet, et renvoie sa réponse telle quelle. L'émulateur remplace le module RF.

## 2. Liaison CN101

- **UART 18 750 bauds, 8 bits, parité paire, 1 stop (8E1)**, niveaux 0/5 V, repos à l'état haut.
- **Pas de trame** : ni en-tête, ni longueur, ni somme de contrôle. Le module répond au premier octet, le code de commande.
- **Le distributeur coupe la réponse au premier silence d'environ 10 ms.** Une réponse longue (une page de 129 octets) doit partir d'un seul bloc, sans pause.
- **Délai d'attente d'environ 200 ms.** Au-delà, picodaemon recommence la session (`F7`, puis routine de réglage), ce qui fait bouger la carte dans le lecteur. Une réponse arrivée en retard peut aussi se décaler sur la commande suivante.
- La commande `4D` envoyée par le jeu est suivie de **8 octets `00` de bourrage**. Le module doit les ignorer, et non les traiter comme des commandes.

## 3. Commandes

| Distributeur → module | Module → distributeur | Rôle |
|---|---|---|
| `F7` | `0A` | réinitialisation |
| `38` | `0A` | début et fin de la routine de réglage |
| `48` | `1A 40` (radio inactive) | état |
| `28` | `0A` | porteuse en marche |
| `68 01 xx` | `0A` | réglage (`xx` = `D6`, `D7`, `D8`) |
| `4D` [+ 8 × `00`] | `0B` + 8 premiers octets de l'en-tête (`03 36 00 01` + identifiant sur 4 octets) | identification ; `4A 01` si aucune carte |
| `2D` + identifiant (4) + mot de passe (4) | `8B` + pointeur (2) | authentification ; l'émulateur accepte tout mot de passe |
| `0D` + bloc (2, gros-boutiste) | `2B` + 128 octets | lecture de 16 blocs de 8 octets (une page) |
| `ED` | `8B 00 00` | pointeur d'écriture remis au bloc 0 |
| `8D` + n (2) | `8B` + pointeur (2) | **le pointeur AVANCE de n blocs** (ce n'est pas une adresse) |
| `CD` + 8 octets | `8B` + pointeur suivant (2) | écrit le bloc pointé, puis le pointeur avance d'un bloc |
| `6D` + masque (2) | `0A` | envoyé avant la relecture de l'en-tête ; rôle inconnu |
| `AD` + identifiant (4) | `0A` | rôle inconnu |
| autre | `2A 00` | commande inconnue |

picodaemon suit le pointeur d'écriture à partir des deux octets de **chaque** réponse `8B`. Pour atteindre un bloc, il envoie `ED` si le pointeur est inconnu ou au-delà de la cible, puis `8D` avec l'écart.

### Codes de réponse vus par picodaemon

`0A`, `2B`, `4B`, `8B` et les codes non listés : succès. `1A` → erreur `88`, `3A` → `89`, `2A` → `8A`, `4A` → `8B`, `5A` → `8C`, `CB` → `8D`.

### Routine de réglage (`D2`)

La commande série `D2 '1'` n'est pas relayée : le distributeur lance lui-même `38`, `28`, `68 01 D6`, puis trois fois `4D`, `2D` + identifiant + `FF FF FF FF`, `0D 00 00`, `8D 00 00`, `ED`, puis `68 01 D7`/`D8`/`D7` et `38`. Dans cette routine, le délai d'attente de la réponse à `0D 00 00` est plus court que pour un `D1` : l'en-tête doit être servi immédiatement.

### Temps de réponse du module d'origine

`F7`, `28` : 4,4 ms ; `68` : 2,1 ms ; `4D` : 6 ms ; `2D` : 8,8 ms ; `0D` : 31 ms, puis 129 octets en 69 ms ; `8D` : 5,3 ms ; `ED` : 4,1 ms ; `CD` : 11,7 ms.

## 4. Contenu de la carte

- 2048 octets = **256 blocs de 8 octets**, lus par pages de 16 blocs (pages 0 à 15).
- Blocs 0 à 9 : **en-tête** ; blocs 10 à 160 : image du permis ; blocs 161 à 255 : reste.

### Carte ID8 vierge

picodaemon reconnaît une carte neuve à cet en-tête :

| Offset | Contenu |
|---|---|
| 0x00 | `03 36 00 01` + identifiant de puce (4) |
| 0x10 | `"BML "` + 4 × `00` |
| 0x2C | numéro de carte (4, gros-boutiste, **23 bits au plus**) |
| 0x30–0x37 | `FF F0` × 4 |
| 0x40 | `"InitialD"` |
| 0x48 | `AA 55` |
| 0x4A–0x7F | `FF` |

Le reste est à zéro jusqu'à 0x75F, puis `FF` jusqu'à 0x7FD et `55 AA` à 0x7FE.

Le jeu calcule un numéro à 11 chiffres (`8` + 10 chiffres) à partir du numéro de carte, et affiche `-----------` si le numéro dépasse 23 bits. L'émulateur utilise donc `00` + les 23 bits de poids faible de l'UID Mifare.

### Rangement sur une Mifare 4K

Le bloc ID8 n (8 octets) va dans la moitié `n & 1` du bloc de données Mifare `n / 2`. Les 128 blocs Mifare utilisés sont les blocs de données des secteurs 1 à 31 (3 blocs chacun), puis des secteurs 32 à 34 (15 blocs chacun). Clé A d'usine.

## 5. Choix de l'émulateur

- **Cache de page 0** (en-tête), servi immédiatement à `4D` et `0D 00 00`.
- **5 emplacements de page en RAM**, remplis pendant les silences de la liaison. Une lecture Mifare d'une page prend environ 140 ms, ce qui est trop près du délai d'attente.
- **Lecture anticipée** : pendant l'envoi d'une page (76 ms), la page suivante est lue sur la carte. La liaison est réalimentée entre deux opérations Mifare, pour ne jamais laisser de silence.
- **Écritures directes et vérifiées** : chaque `CD` est écrit sur la carte, relu et comparé (3 essais), avant de répondre. Il n'y a pas d'écriture différée : la relecture de vérification du jeu passerait par le cache et masquerait un échec.
- **Interface I2C rapide** (`PN532_I2C_Rapide`) : chaque réponse du PN532 est lue en une seule transaction I2C.
- **Formatage d'une Mifare d'usine** : l'en-tête vierge est préparé en RAM et servi tout de suite. L'écriture sur la carte se fait bloc par bloc pendant les silences, et reprend là où elle s'était arrêtée.

Temps mesurés en jeu : lecture de page à 77 ms (le temps de transmission), `CD` à 40–70 ms, aucune session relancée.
