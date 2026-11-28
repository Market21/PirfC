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
sudo apt install -y build-essential cmake gdb git
```

`build-essential` fournit `gcc`, `make` et les headers libc. DietPi étant
basé sur Debian, `apt` fonctionne comme sur Raspberry Pi OS.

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

Sortie attendue :

```
PirfC v0.1.0
Carte : Raspberry Pi Model B Rev 2
PirfC prêt.
```

> Débogage en mode texte, sans VS Code :
> ```bash
> gdb -tui build/pirfc
> ```

---

## 5. Structure du projet

```
PirfC/
├── CMakeLists.txt          # Build CMake (cible : exécutable "pirfc")
├── include/
│   └── pirfc.h             # API publique du projet
├── src/
│   ├── main.c              # Point d'entrée
│   └── pirfc.c             # Fonctions utilitaires (détection carte, ...)
├── .vscode/
│   ├── settings.json       # Réglages (format, LF/UTF-8, SSH FS)
│   ├── c_cpp_properties.json  # IntelliSense (fichiers du Pi, C11)
│   ├── tasks.json          # Tâches cmake configure / build / run via SSH
│   └── launch.json         # Débogage GDB sur le Pi (via SSH)
└── README.md
```

## 6. Étapes suivantes

- Pour accéder aux **GPIO** du Pi Model B Rev 2 : installer
  `libgpiod-dev` (`sudo apt install libgpiod-dev`) et décommenter/ajouter
  dans `CMakeLists.txt` :
  ```cmake
  target_link_libraries(pirfc PRIVATE gpiod)
  ```
  puis ajouter le code dans `src/main.c` (les `TODO` indiquent les emplacements).
- Pour les **requêtes système temps réel** : vérifier la présence de
  `librpi-gpio` ou utiliser `pigpio` (`sudo apt install pigpio libpigpio-dev`).
