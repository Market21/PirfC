# PirfC

Base de projet **C** pour **Raspberry Pi Model B Rev 2**, conçue pour être
**compilée directement sur le Raspberry Pi**, pilotée depuis VS Code sur le
PC en **SSH** : édition des fichiers via **SFTP** (extension *SSH FS* ou
*Remote File*) et compilation / exécution / débogage dans le **terminal
SSH**.

- Langage : C11 (avertissements `-Wall -Wextra -Wpedantic` actifs)
- Build : CMake ≥ 3.13 (exécuté sur le Pi)
- Débogage : GDB (`launch.json` fourni, GDB tourne sur le Pi via SSH)
- Cible : **DietPi** sur Pi Model B Rev 2 — tout Linux ARM fonctionnant
  nativement sur le Pi convient (le code est indépendant de la distribution).

> **Pourquoi pas l'extension Remote - SSH ?** Le « VS Code Server » qu'elle
> installe sur la machine distante n'existe pas pour l'**ARMv6 32 bits** du
> Pi Model B Rev 2 : la connexion ne peut pas s'établir. On reste donc en
> SSH « classique » : VS Code tourne sur le PC, les fichiers sources sont
> édités **directement sur le Pi** via SFTP, et toutes les commandes
> (build, exécution, débogage) s'exécutent sur le Pi.

---

## 1. Préparer le Raspberry Pi

### 1.1 Activer SSH sur le Pi

Sous DietPi, SSH est proposé dès la première installation (outil
`dietpi-firstrun`). Pour le vérifier ou changer ses réglages :

```bash
sudo dietpi-config          # Advanced Options → SSH
                             # (choix du serveur, port, activation)
sudo systemctl enable --now ssh
```

> Alternative : éditer `/boot/dietpi.txt` avant le premier démarrage
> (`CONFIG_SSH_TARGET_PORT=22`) pour forcer la configuration.

### 1.2 Trouver l'adresse IP du Pi

Sur le Pi (clavier + écran) :

```bash
ip a | grep inet
```

Ou depuis le PC, si le Pi est résolu par mDNS — le nom d'hôte DietPi par
défaut est `DietPi`, donc `dietpi.local` (sauf si vous l'avez renommé) :

```bash
ping dietpi.local
```

### 1.3 Installer les paquets nécessaires (sur le Pi)

```bash
sudo apt update
sudo apt install -y build-essential cmake gdb git pigpio libpigpio-dev libmosquitto-dev mosquitto mosquitto-clients i2c-tools
```

`build-essential` fournit `gcc`, `make` et les headers libc. `pigpio`
et `libpigpio-dev` sont nécessaires au lecteur DHT11 (voir section 6).
`libmosquitto-dev` et `mosquitto` sont nécessaires au pilotage web
(voir section 10). `i2c-tools` sert à vérifier le bus de l'écran OLED
(voir section 7).
DietPi étant basé sur Debian, `apt` fonctionne comme sur Raspberry Pi OS.

L'écran OLED est relié aux broches I2C du Pi : activer l'interface
une seule fois, puis vérifier après redémarrage.

```bash
sudo dietpi-config          # Advanced Options → I2C (état : Enabled)
ls /dev/i2c-1               # le bus doit exister
sudo i2cdetect -y 1         # l'écran doit apparaître à l'adresse 3c
```

---

## 2. Transférer le projet sur le Pi

C'est **cette copie sur le Pi** qui sera éditée dans VS Code (via SFTP) et
compilée. Deux méthodes au choix pour la copie initiale.

### Option A — `scp` (copie directe)

Sous DietPi, l'utilisateur par défaut est `dietpi` (et non `pi`) :

```bash
# Depuis le PC, à la racine de PirfC :
scp -r . dietpi@<IP_DU_PI>:~/PirfC
```

### Option B — `git` (recommandé)

```bash
# Sur le PC : pousser le dépôt vers un remote (GitHub, GitLab, ...),
# puis sur le Pi :
git clone <URL_DU_DEPOT> ~/PirfC
```

Pour les mises à jour suivantes, un simple `git pull` sur le Pi suffit.

> Le projet vit maintenant sur le Pi. Pour garder le dépôt local du PC à
> jour : commits et `git push` depuis le Pi (dans le terminal SSH), puis
> `git pull` sur le PC.

---

## 3. Travailler depuis VS Code : SSH + SFTP

- **Terminal SSH** (terminal intégré de VS Code) : compiler, exécuter,
  déboguer — tout se passe sur le Pi.
- **Extension SFTP** : éditer les fichiers directement sur le Pi.
  *SSH FS* (recommandé) ou *Remote File*.

### 3.1 Configurer la connexion SSH

Fichier `%USERPROFILE%\.ssh\config` sur le PC (à créer s'il n'existe pas) :

```
Host pirfpi
    HostName <IP_DU_PI>     # ex. 192.168.1.24 ou dietpi.local
    User dietpi             # utilisateur par défaut sous DietPi ('pi' sinon)
    Port 22
    IdentityFile ~/.ssh/id_ed25519    # optionnel (clé), sinon mot de passe
```

> Astuce clé publique : `ssh-keygen -t ed25519` puis
> `ssh-copy-id dietpi@<IP_DU_PI>` (ou copier le contenu de
> `id_ed25519.pub` dans `~/.ssh/authorized_keys` sur le Pi) pour
> éviter de taper le mot de passe à chaque connexion.

### 3.2 Installer l'extension SFTP

Dans VS Code (`Ctrl+Shift+X`), au choix :

- **SSH FS** (`kelvin.vscode-sshfs`) — recommandé : monte le dossier
  distant du Pi dans l'Explorateur VS Code ; on édite et sauvegarde les
  fichiers **directement sur le Pi** (chaque `Ctrl+S` envoie le fichier
  via SFTP, aucune synchronisation manuelle).
- **Remote File** — alternative : ouvrir / enregistrer des fichiers
  individuels via SFTP.

### 3.3 Configurer SSH FS

`Ctrl+Shift+P` → **SSH FS: Configure** (les profils sont stockés dans les
réglages utilisateur), puis ajouter un profil :

```jsonc
{
    "sshfs.configurations": [
        {
            "name": "pirfpi",
            "host": "<IP_DU_PI>",       // ou "dietpi.local"
            "port": 22,
            "username": "dietpi",        // 'pi' sinon
            "root": "/home/dietpi/PirfC", // dossier du projet sur le Pi
            // Authentification, au choix :
            "password": "<MOT_DE_PASSE>"
            // ou clé privée :
            // "privateKeyPath": "%USERPROFILE%\\.ssh\\id_ed25519"
        }
    ]
}
```

Puis `Ctrl+Shift+P` → **SSH FS: Open as Workspace folder** → `pirfpi` :
le dossier `~/PirfC` du Pi s'ouvre comme espace de travail, comme si
c'était un dossier local. Voir la page de l'extension pour toutes les
options (mot de passe enregistré, agent SSH, etc.).

### 3.4 Ouvrir un terminal SSH

Terminal intégré de VS Code (`Ctrl+ù` sur clavier français, ou
*Terminal → New Terminal*), puis :

```bash
ssh pirfpi
```

Toutes les commandes de la section 4 s'exécutent dans ce terminal,
sur le Pi.

---

## 4. Compiler, exécuter, déboguer

### Depuis VS Code (dossier du Pi ouvert via SSH FS)

| Action | Raccourci / commande |
|---|---|
| Compiler | `Ctrl+Shift+B` (tâche `pirfc-build`, lancée sur le Pi via SSH) |
| Compiler + exécuter | Tâche `pirfc-run` (`Ctrl+Shift+P` → *Tasks: Run Task*) |
| Déboguer | `F5` — GDB tourne **sur le Pi**, piloté depuis VS Code via SSH |

- Les tâches `.vscode/tasks.json` appellent `ssh pirfpi …` : elles
  supposent le `Host pirfpi` de la section 3.1.
- Le débogage (`launch.json`) utilise les chemins `/home/dietpi/PirfC` :
  adaptez-les si l'utilisateur du Pi n'est pas `dietpi`.

### Depuis un terminal SSH (sur le Pi)

```bash
cd ~/PirfC
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build
./build/pirfc
```

Sortie attendue (voir section 9 : le programme effectue le test radio
émission/réception avec des trames aléatoires, boucle infinie :
`Ctrl+C` pour arrêter) :

```
PirfC v0.1.0
Carte : Raspberry Pi Model B Rev 2
Test radio : émission GPIO 17, réception GPIO 27 (Ctrl+C pour arrêter).
Trame émise : 48C1A03F52B6D9E470137
Réception 0 : 48C1A03F52B6D9E470137 (identique à l'émission)
Trame émise : 93FA2D64B0E7C815A2F3B
Réception 1 : 93FA2D64B0E7C815A2F3B (identique à l'émission)
...
```

> Débogage en mode texte, sans VS Code :
> ```bash
> gdb -tui build/pirfc
> ```

---

## 5. Structure du projet

```
PirfC/
├── CMakeLists.txt           # Build CMake (cible : exécutable "pirfc")
├── pirfc-console.sh          # Menu interactif en SSH (service en pause)
├── include/
│   ├── config.h             # Réglages : GPIO, délais, chemins, topics
│   ├── console.h            # Aides de saisie clavier des menus
│   ├── chacon.h             # Prises Chacon 54655 (RSL366T, code fixe)
│   ├── mcz_frame.h          # Trames MCZ (puissance, ventilation, modes)
│   ├── mode_web.h           # Mode 6 : pilotage web (MQTT)
│   ├── modes_test.h         # Modes de test interactifs (1 à 5)
│   ├── oled.h               # Écran OLED SSD1306 (I2C via pigpiod)
│   ├── pirfc.h              # API publique du projet
│   ├── pirfc_mqtt.h         # Client MQTT (échanges avec la page web)
│   └── regul.h              # Mode REGUL : régulation en température
├── src/
│   ├── main.c               # Point d'entrée, menu et sous-commandes
│   ├── chacon.c             # Prises Chacon 54655 (RSL366T, code fixe)
│   ├── console.c            # Saisies clavier des menus
│   ├── mcz_frame.c          # Construction des trames MCZ
│   ├── mode_web.c           # Pilotage web (mode 6)
│   ├── modes_test.c         # Modes de test interactifs (1 à 5)
│   ├── mqtt.c               # Client MQTT (libmosquitto)
│   ├── oled.c               # Écran OLED SSD1306 128x64 (I2C)
│   ├── outils.c             # Journalisation CSV des trames reçues
│   ├── pirfc.c              # Fonctions utilitaires (détection carte, DHT11)
│   ├── regul.c              # Mode REGUL : régulation en température
│   └── signal.c             # Émission / réception Manchester (via pigpiod)
├── tests/
│   └── test_regul.c         # Tests unitaires du module regul
├── web/
│   ├── index.html           # Page de pilotage (HTML + JS + graphique)
│   ├── chart.umd.min.js     # Chart.js (graphique, servi localement)
│   ├── mqtt.min.js          # Client MQTT navigateur (mqtt.js, servi localement)
│   └── serve.py             # Serveur web (python3, port 80)
├── install/
│   ├── mosquitto-pirfc.conf # Listener mosquitto MQTT + WebSocket
│   ├── pirfc.service        # Service systemd : pilotage web (mode 6)
│   └── pirfc-web.service    # Service systemd : serveur web
├── .vscode/
│   ├── settings.json       # Réglages (format, LF/UTF-8, SSH FS)
│   ├── c_cpp_properties.json  # IntelliSense (fichiers du Pi, C11)
│   ├── tasks.json          # Tâches cmake configure / build / run via SSH
│   └── launch.json         # Débogage GDB sur le Pi (via SSH)
└── README.md
```

## 6. Capteur DHT11 (GPIO 4)

Le programme lit un capteur **DHT11** (température / humidité) connecté
au **GPIO 4** (broche physique 7) et affiche les mesures toutes les 2 s.
L'accès GPIO se fait par le daemon **pigpiod** : le programme n'a pas
besoin des droits root, mais le daemon doit être actif :

```bash
sudo systemctl enable --now pigpiod   # sur le Pi, une seule fois
```

### Câblage du DHT11

| DHT11 | Pi Model B Rev 2 (broche physique) |
|---|---|
| VCC (1) | 3,3 V — broche 1 |
| DATA (2) | GPIO 4 — broche 7 |
| GND (4) | Masse — broche 9 |

> Les modules DHT11 à 3 broches embarquent déjà une résistance de
> pull-up ; avec un capteur nu, ajouter une résistance de 4,7 à 10 kΩ
> entre DATA et 3,3 V (le pull-up interne du Pi peut aussi suffire sur
> des câbles courts).

### Rôle de chaque fichier

- `include/pirfc.h` : API du lecteur DHT11 (`pirfc_dht11_init`,
  `pirfc_dht11_read`, `pirfc_dht11_cleanup`).
- `src/pirfc.c` : implémentation — trame 40 bits décodée depuis les
  horodatages d'impulsions fournis par pigpiod (checksum vérifié).
- `src/main.c` : boucle principale — lecture et affichage toutes les 2 s.

## 7. Écran OLED (SSD1306, I2C)

Un écran OLED **128x64** à base de **SSD1306** (module Elegoo 0.96") est
connecté aux broches **SDA/SCL** du Pi. Il est piloté par le même daemon
**pigpiod** que le DHT11 et la radio (`i2c_open` / `i2c_write_device`) :
aucune bibliothèque d'écran à installer, le pilote complet est dans
`src/oled.c`.

### Câblage de l'écran

| OLED | Pi Model B Rev 2 (broche physique) |
|---|---|
| VCC | 3,3 V — broche 1 |
| GND | Masse — broche 9 |
| SDA | GPIO 2 — broche 3 |
| SCL | GPIO 3 — broche 5 |

> L'interface I2C doit être activée (section 1.3). Si l'écran ne
> répond pas, vérifier son adresse avec `i2cdetect -y 1` (usuellement
> 0x3C, parfois 0x3D) et ajuster `OLED_I2C_ADDR` dans
> `include/config.h`.

### Afficher des informations

L'écran offre **8 lignes de 21 caractères** (police fixe 5x8). La
fonction `pirfc_oled_printf` (`include/oled.h`) formate comme `printf`
et affiche une ligne entière, le reste de la ligne étant effacé :

```c
if (pirfc_oled_init() == 0) {
  pirfc_oled_printf(0, "PirfC");
  pirfc_oled_printf(2, "Temp : %d °C", temp);
  pirfc_oled_printf(3, "Hum  : %d %%", hum);
  pirfc_oled_cleanup();  /* à l'arrêt : éteint l'écran */
}
```

Les caractères accentués ne sont pas affichables avec cette police
fixe ; le symbole « ° » est reconnu.

Premier exemple intégré : la **température mesurée** par le DHT11.

- Mode 2 (lecture DHT11) : chaque mesure — ou chaque échec de lecture —
  est envoyée à l'écran pendant le test.
- Mode 6 (pilotage web) : l'écran affiche en permanence les mesures
  et l'état du poêle, rafraîchis à chaque mesure ou commande :

```
PirfC - Poele
Poele : Eteint          <- ou « Allume »
Temp : 20 °C
Hum  : 63 %
Puissance : 1
Ventilation : auto      <- ou « Ventilation : 1 » à « 5 »
```

Dans les deux cas, un écran absent ou mal câblé n'empêche pas le
programme de fonctionner : un message signale simplement que
l'affichage est ignoré.

## 8. Prises Chacon (RSL366T, code fixe)

Le pilotage des prises du set **Chacon 54655** (prises RSL3660R-F +
télécommande RSL366T) passe par le **même émetteur FS1000A** que le
poêle : les deux protocoles cohabitent sur le GPIO 17 sans se gêner.

Ces prises n'ont **pas de mode apprentissage** : leur adresse est le
code fixe choisi par les sélecteurs au dos de la prise — un **groupe
(A à D)** et un **canal (1 à 4)**. La télécommande n'est pas
nécessaire au pilotage.

### Commandes

```bash
./build/pirfc chacon on           # allume la prise par défaut (config.h)
./build/pirfc chacon off          # éteint la prise par défaut
./build/pirfc chacon on 2 3       # allume la prise groupe B canal 3
./build/pirfc chacon scan         # balayage : identifie une prise inconnue
```

La prise par défaut (groupe et canal) se règle dans `include/config.h`
(`CHACON_GROUPE`, `CHACON_CANAL`).

### Protocole (déterminé par balayage)

Le protocole est celui du pilote « rsl366 » de pilight, adapté pour
la RSL366T — il diffère de celui des prises RSL366R (Chacon 54660) :

- une trame = 12 symboles de 4 impulsions puis un verrou ;
- un symbole 0 = porteuse T, silence 3T, porteuse 3T, silence T ; un
  symbole 1 = porteuse T, silence 3T, porteuse T, silence 3T ;
- **T = 385 µs** : valeur médiane de la fenêtre de mesure de la
  RSL366T (375-395 µs selon pilight), **vérifiée sur une prise du
  set 54655** — la valeur d'émission de pilight (480 µs) est refusée
  par son décodeur ;
- symboles 0-3 : le groupe en one-hot (A = 1000, ..., D = 0001) ;
- symboles 4-7 : le canal en one-hot (1 = 1000, ..., 4 = 0001) ;
- symbole 11 : 0 pour allumer, 1 pour éteindre ;
- verrou : porteuse T puis silence ~13 ms ; trame émise 10 fois.

`pirfc chacon scan` balaie les deux durées T candidates et les 16
adresses possibles (une commande ON puis OFF par test) : la prise
clique au test correspondant à ses sélecteurs, ce qui l'identifie.

- `include/chacon.h` : API (`pirfc_chacon_send`, `pirfc_chacon_scan`).
- `src/chacon.c` : émission par onde pigpiod (timing exact), comme
  `signal.c` pour le poêle.
- `src/main.c` : sous-commande `pirfc chacon`.

## 9. Émission radio (Manchester)

`pirfc_signal_send(gpio, trame_hexa)` (implémentée dans `src/signal.c`)
émet une trame radio sur le GPIO relié à un émetteur OOK 433 MHz :

- la trame est émise **5 fois**, les répétitions séparées par **9 bits
  à 0** ;
- chaque trame contient **7 messages de 12 bits utiles** (24 bits sur
  l'air, encodés en **Manchester** IEEE 802.3 : 1 = haut puis bas,
  0 = bas puis haut) ;
- chaque message est précédé de la synchronisation **011** ;
- le demi-bit dure **415 µs**.

La trame hexa contient les bits utiles : 7 × 12 = 84 bits, soit
**21 chiffres hexa** (préfixe `0x` accepté) :

```c
/* Émetteur relié au GPIO 17 (broche physique 11) : */
if (pirfc_signal_send(17, "ABC123DEF456789012345") != 0) {
    fprintf(stderr, "Émission impossible (pigpiod ? format ?)\n");
}
```

Le timing est assuré par une onde matérielle pigpio : pas de
`nanosleep` en espace utilisateur, le signal reste exact même sur
l'ARMv6. L'appel bloque pendant l'émission (~0,41 s).

### Réception

`pirfc_signal_receive(gpio, tampon, taille, delai_ms)` décode le
signal reçu sur le GPIO d'un récepteur OOK 433 MHz, avec le même
protocole. L'ancre de décodage est le séparateur de 9 zéros suivi de
la sync `011` ; la trame des 7 × 12 bits est ensuite reconstruite et
rendue au format hexa (21 chiffres) :

```c
char frame[22];

/* Récepteur relié au GPIO 27 (broche physique 13) : */
if (pirfc_signal_receive(27, frame, sizeof(frame), 5000) == 0) {
    printf("Trame reçue : %s\n", frame);
} else {
    printf("Aucune trame valide en 5 s.\n");
}
```

L'écoute se fait par fenêtres de 250 ms, chaque front horodaté par
pigpiod : le décodage ne dépend pas de l'ordonnanceur Linux. Prévoir
un délai d'au moins 500 ms — une émission dure 0,41 s (5 répétitions).

> Test sans radio : relier directement le GPIO émetteur au GPIO
> récepteur (masse commune), émettre puis recevoir. Les deux GPIO
> peuvent être sur le même Pi.

### Programme de test (src/main.c)

Le programme principal implémente ce test : après un `fork()`, un
processus **génère une trame aléatoire** (`pirfc_outils_random_frame`)
et l'émet sur le **GPIO 17** toutes les 3 s, pendant que l'autre
écoute en continu sur le **GPIO 27** (écoutes de 2 s). La trame
attendue est publiée dans un **tube** avant chaque émission : le
récepteur la compare à la trame décodée, puis la journalise dans
`trames.log` (voir ci-dessous). La lecture du DHT11 est désactivée
dans ce mode (bloc `#if 0` dans `main.c`).

Sortie attendue (boucle directe GPIO 17 → GPIO 27) :

```
PirfC v0.1.0
Carte : Raspberry Pi Model B Rev 2
Test radio : émission GPIO 17, réception GPIO 27 (Ctrl+C pour arrêter).
Trames aléatoires, comparées via un tube. Boucle directe : relier GPIO 17 à GPIO 27, masse commune.
Trame émise : 48C1A03F52B6D9E470137
Réception 0 : 48C1A03F52B6D9E470137 (identique à l'émission)
Trame émise : 93FA2D64B0E7C815A2F3B
Réception 1 : 93FA2D64B0E7C815A2F3B (identique à l'émission)
...
```

### Journalisation des trames reçues

Chaque trame reçue est enregistrée par `pirfc_outils_log_frame`
(`src/outils.c`) dans le fichier `trames.log` (répertoire
d'exécution), au format CSV : horodatage local, trame brute
(7 × 24 bits Manchester, 42 chiffres hexa, sans les syncs 011) et
données utiles (7 × 12 bits, 21 chiffres hexa) :

```
horodatage,trame_brute,donnees_utiles
2026-11-28 22:14:03.123,34D25B69A78C1D2E5F3A6B7C,ABC123DEF456789012345
```

La trame brute est reconstruite à partir des données utiles : le
décodage Manchester étant validé à la réception, elle correspond
exactement à ce qui a été capté sur l'air.

## 10. Pilotage web (page web + MQTT)

Le **mode 6 du menu** (`6 - Pilotage web (MQTT)`) permet de piloter le
poêle depuis une page web et de suivre température / humidité en
temps réel. Le programme se connecte au broker **mosquitto** du Pi
(paquet `libmosquitto-dev` à installer), la page web dialogue aussi
avec le broker — en **MQTT sur WebSocket** (port 9001). Le serveur
web (`web/serve.py`) ne fait que distribuer la page : tous les
échanges applicatifs passent par mosquitto.

```
Navigateur ──HTTP──> serve.py (port 80)         page web
Navigateur ──MQTT/WS──> mosquitto (port 9001)
pirfc (mode 6) ──MQTT──> mosquitto (port 1883)
```

### 10.1 Installation sur le Pi (une seule fois)

```bash
sudo apt install -y libmosquitto-dev mosquitto-clients
sudo cp install/mosquitto-pirfc.conf /etc/mosquitto/conf.d/pirfc.conf
sudo systemctl restart mosquitto
```

La configuration ajoute deux listeners au broker : **1883** (MQTT,
programme C et clients `mosquitto_pub/sub`) et **9001**
(WebSocket, page web), sans authentification (réseau local de test).

### 10.2 Lancement au démarrage (services systemd)

Le programme et la page web démarrent automatiquement à la mise sous
tension du Pi. Installation (une seule fois, après compilation) :

```bash
sudo cp install/pirfc.service install/pirfc-web.service /etc/systemd/system/
sudo systemctl daemon-reload
sudo systemctl enable --now pirfc pirfc-web
```

- `pirfc.service` lance `./build/pirfc web` (mode 6, sans menu) ;
  journal : `journalctl -u pirfc -f`
- `pirfc-web.service` lance le serveur de la page (port 80, lié
  sans root grâce à la capacité systemd `CAP_NET_BIND_SERVICE`) ;
- mosquitto et pigpiod sont déjà des services activés.

La page est disponible dès le boot : **http://poele.home** — le nom
`poele` vient du hostname du Pi (`/etc/hostname`), résolu par la
Livebox pour les clients DHCP. Elle reste aussi accessible par
**http://\<ip-du-pi\>**. Pour un autre nom, changer le hostname puis
renouveler le bail DHCP (redémarrage du Pi le plus simple).
Gestion manuelle : `sudo systemctl stop|start|restart pirfc pirfc-web`.

### 10.2 Menu interactif en SSH (sans arrêter le service)

Le service occupe le MQTT et la radio. Pour retrouver le menu complet
en SSH, le script fourni met le service en pause le temps de la
session, puis le relance à la sortie :

```bash
cd ~/PirfC
./pirfc-console.sh
```

Équivalent manuel : `sudo systemctl stop pirfc`, `./build/pirfc`,
puis `sudo systemctl start pirfc`. Le programme accepte aussi le
lancement direct d'un mode : `./build/pirfc web` (mode 6, sans menu).

### 10.3 Topics MQTT

| Topic | Direction | Payload | Rôle |
|---|---|---|---|
| `pirfc/cmd/mode` | page → pirfc | `auto` / `man` | Mode AUTO (régulation par le poêle) ou MANUEL (ON, réglages courants) |
| `pirfc/cmd/power` | page → pirfc | `1`..`5` | Puissance (prise en compte à l'envoi suivant) |
| `pirfc/cmd/fan` | page → pirfc | `1`..`5` / `auto` | Ventilation |
| `pirfc/cmd/onoff` | page → pirfc | `on` / `off` | Émet la trame puissance avec les réglages définis |
| `pirfc/cmd/frame` | page → pirfc | 21 chiffres hexa | Émission d'une trame brute |
| `pirfc/cmd/regul` | page → pirfc | `on` / `off` | Active / désactive le mode REGUL |
| `pirfc/cmd/regul/tmin` / `tmax` | page → pirfc | ex. `19` | Seuils de température de la régulation (°C) |
| `pirfc/cmd/regul/delai/bas` / `haut` / `verrou` / `mini` | page → pirfc | minutes | Temporisations : allumage, extinction, verrouillage, durée mini |
| `pirfc/tele/temp` | pirfc → page | ex. `21` | Température DHT11, toutes les 5 s (retenu) |
| `pirfc/tele/hum` | pirfc → page | ex. `45` | Humidité DHT11, toutes les 5 s (retenu) |
| `pirfc/tele/etat` | pirfc → page | JSON | État : `{"mode":"man","power":3,"fan":2,"on":true,"frame":"...","regul":{...}}` (retenu) |

### 10.4 Page web

La page (thème sombre épuré, adaptée à une mise en produit avec le
poêle) propose : état de connexion au broker (pastille « En ligne »),
mesures en grand format (température / humidité, état Allumé/Éteint),
boutons de mode **AUTO** / **MANUEL**, segments de **puissance** et de
**ventilation** (avec auto), boutons **Allumer** / **Éteindre**, la
carte **Régulation** (activation du mode REGUL, seuils de température
et menu repliable des temporisations, en minutes), le graphique 24 h,
et une section repliable « Détails techniques » :
état du poêle, dernière trame découpée (identifiant, commande,
marqueur, checksum), émission d'une trame brute et journal des
échanges. La page se connecte automatiquement au broker de la
machine qui la sert (`ws://<ip-du-pi>:9001`), modifiable dans
« Connexion au broker ».

Chaque trame émise sur commande web est aussi journalisée dans
`trames.log` (comme en mode 5).

### 10.5 Historique et graphique 24 h

En mode 6, le programme historise ses mesures dans **`mesures.csv`**
(répertoire d'exécution, créé au démarrage du mode) :

```
epoch;temp;hum;puissance;ventilation
1796156914;18;63;0;0
1796156929;18;63;4;3
```

- une ligne par **minute** (température, humidité, état du poêle) ;
- une ligne **à chaque changement d'état** (commande mode, puissance,
  ventilation, ON/OFF) ;
- puissance et ventilation valent **0 quand le poêle est OFF** ;
- les lignes de plus de **24 h** sont purgées une fois par heure : ce
  fichier reste dédié au graphique de la page (~30 Ko).

Chaque ligne est aussi ajoutée à une **archive hebdomadaire**,
**`archive/mesures-AAAA-SNN.csv`** (semaine ISO, par ex.
`mesures-2025-W48.csv`) : un fichier par semaine, jamais purgé
(~210 Ko par semaine, ~11 Mo par an). Le changement de semaine ouvre
le fichier suivant sans coupure ni doublon ; `mesures.csv` garde ses
24 h glissantes pour le graphique.

Le serveur web expose ce fichier sur **`/historique.csv`** : la page
l'affiche en graphique (Chart.js, servi localement) — température et
humidité à gauche, puissance et ventilation (escaliers, 0 = OFF,
6 = ventilation auto) à droite. Le graphique se recharge toutes les
30 s et reçoit en direct les mesures toutes les 5 s.

### 10.6 Mode REGUL (régulation en température)

Activable depuis la carte **Régulation** de la page, le mode REGUL
pilote le poêle en mode manuel selon la température ambiante (DHT11) :

- **allumage** : température sous le seuil minimum (19 °C par défaut)
  pendant 15 minutes continues → allumage à puissance 1, ventilation 3 ;
- **extinction** : température au-dessus du seuil maximum (21 °C par
  défaut) pendant 15 minutes continues ;
- **durée mini** : après un allumage, le poêle fonctionne au moins une
  heure, même si le seuil maximum est atteint entre-temps ;
- **verrouillage** : après une extinction, aucun rallumage pendant une
  heure, même si la température repasse sous le seuil minimum.

Seuils et temporisations sont réglables depuis la page (les délais en
minutes, 1 à 1440) et publiés dans l'état (`regul` du JSON
`pirfc/tele/etat`). Une commande manuelle (mode AUTO/MANUEL ou ON/OFF)
désactive la régulation : l'utilisateur reprend la main. La logique
(seule la décision, sans E/S) vit dans `src/regul.c`, testée sans
matériel par `tests/test_regul.c` :

```
cmake -DPIRFC_BUILD_TESTS=ON .. && cmake --build . && ctest
```

## 11. Étapes suivantes

- Ajouter l'**enregistrement des mesures** dans un fichier CSV ou l'envoi
  à un serveur distant pour une surveillance continue.
- Pour d'autres **GPIO** : réutiliser les fonctions `pigpiod_if2` déjà
  liées (`set_mode`, `gpio_write`, `callback`, ...).
- Pour les **requêtes système temps réel** : évaluer `librpi-gpio` ou
  le pilotage direct des registres (nécessite `/dev/gpiomem`).
