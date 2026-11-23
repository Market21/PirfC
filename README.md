# PirfC

Base de projet **C** pour **Raspberry Pi Model B Rev 2**, conçue pour être
**compilée directement sur le Raspberry Pi** via l'extension **Remote - SSH**
de Visual Studio Code.

- Langage : C11 (avertissements `-Wall -Wextra -Wpedantic` actifs)
- Build : CMake ≥ 3.13
- Débogage : GDB (`launch.json` fourni)
- Cible : **DietPi** sur Pi Model B Rev 2 — tout Linux ARM fonctionnant
  nativement sur le Pi convient (le code est indépendant de la distribution).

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

Deux méthodes au choix.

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

---

## 3. Configurer l'extension Remote - SSH dans VS Code

### 3.1 Installer l'extension

Dans VS Code (`Ctrl+Shift+X`) : installer **Remote - SSH**
(`ms-vscode-remote.remote-ssh`, éditeur Microsoft).

### 3.2 Configurer la connexion

Fichier `%USERPROFILE%\.ssh\config` sur le PC (à créer s'il n'existe pas) :

```
Host pirfpi
    HostName <IP_DU_PI>     # ex. 192.168.1.42 ou dietpi.local
    User dietpi             # utilisateur par défaut sous DietPi ('pi' sinon)
    Port 22
    IdentityFile ~/.ssh/id_ed25519    # optionnel (clé), sinon mot de passe
```

> Astuce clé publique : `ssh-keygen -t ed25519` puis
> `ssh-copy-id dietpi@<IP_DU_PI>` (ou copier le contenu de
> `id_ed25519.pub` dans `~/.ssh/authorized_keys` sur le Pi) pour
> éviter de taper le mot de passe à chaque connexion.

### 3.3 Se connecter et ouvrir le projet

1. `Ctrl+Shift+P` → **Remote-SSH: Connect to Host…** → `pirfpi`
   (une fenêtre VS Code « distance » s'ouvre).
2. **File → Open Folder…** → `~/PirfC`.
3. VS Code propose d'installer les extensions sur le Pi : accepter pour
   au moins **C/C++** (`ms-vscode.cpptools`). Les fichiers `.vscode/`
   du projet (tâches, débogage, IntelliSense) sont déjà configurés.

---

## 4. Compiler, exécuter, déboguer

### Depuis VS Code (connecté en Remote SSH)

| Action | Raccourci / commande |
|---|---|
| Compiler | `Ctrl+Shift+B` (tâche `pirfc-build`) |
| Compiler + exécuter | Tâche `pirfc-run` (`Ctrl+Shift+P` → *Tasks: Run Task*) |
| Déboguer | `F5` (config `PirfC (gdb)`, GDB s'exécute **sur le Pi**) |

`Ctrl+Shift+B` se charge de tout : configuration CMake puis build.

### Depuis un terminal (sur le Pi)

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
│   ├── settings.json       # Réglages (CMake, format, LF/UTF-8)
│   ├── c_cpp_properties.json  # IntelliSense GCC sur le Pi
│   ├── tasks.json          # Tâches cmake configure / build / run
│   └── launch.json         # Débogage GDB sur le Pi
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
