#!/usr/bin/env python3
"""Serveur web de PirfC : sert la page de pilotage (répertoire web/).

Usage (sur le Raspberry Pi, depuis la racine du projet) :

    python3 web/serve.py          # écoute sur le port 8080
    python3 web/serve.py 9090     # port personnalisé

Le service pirfc-web.service lance ce serveur sur le port 80 :
la page est alors accessible par http://poele.home (nom DHCP du Pi
défini dans /etc/hostname, résolu par la Livebox) ou par
http://<ip-du-pi>.

La page servie (web/index.html) dialogue en MQTT sur WebSocket avec
le broker mosquitto local (port 9001) : ce serveur ne fait que
distribuer les fichiers, aucun échange applicatif ne le traverse.
"""

import http.server
import socketserver
import sys
from pathlib import Path

RACINE_WEB = Path(__file__).resolve().parent
FICHIER_MESURES = RACINE_WEB.parent / "mesures.csv"
PORT_DEFAUT = 8080


class Gestionnaire(http.server.SimpleHTTPRequestHandler):
    """Sert les fichiers de web/ sans mise en cache, plus
    l'historique des mesures (mesures.csv) sous /historique.csv."""

    def __init__(self, *args, **kwargs):
        super().__init__(directory=str(RACINE_WEB), *args, **kwargs)

    def end_headers(self):
        """Désactive le cache : les mises à jour de la page sont
        visibles après un simple rechargement."""
        self.send_header("Cache-Control", "no-store")
        super().end_headers()

    def do_GET(self):
        """Expose l'historique du programme C (hors de web/), puis
        laisse SimpleHTTPRequestHandler servir les fichiers."""
        if self.path.split("?")[0] == "/historique.csv":
            self.servir_fichier(FICHIER_MESURES, "text/csv; charset=utf-8")
            return
        super().do_GET()

    def servir_fichier(self, chemin, type_mime):
        """Sert le contenu d'un fichier hors du répertoire web/."""
        try:
            donnees = chemin.read_bytes()
        except OSError:
            self.send_error(404, "Historique indisponible (le programme "
                                 "tourne-t-il en mode 6 ?)")
            return
        self.send_response(200)
        self.send_header("Content-Type", type_mime)
        self.send_header("Content-Length", str(len(donnees)))
        self.end_headers()
        self.wfile.write(donnees)

    def log_message(self, fmt, *args):
        """Journalise les requêtes sur la sortie d'erreur."""
        sys.stderr.write("%s - %s\n" % (self.address_string(), fmt % args))


class Serveur(socketserver.ThreadingTCPServer):
    """Serveur multi-connexions, redémarrable sans délai (TIME_WAIT)."""

    allow_reuse_address = True
    daemon_threads = True


def main():
    port = int(sys.argv[1]) if len(sys.argv) > 1 else PORT_DEFAUT
    with Serveur(("", port), Gestionnaire) as httpd:
        print("Serveur web PirfC : http://<ip-du-pi>:%d (répertoire %s)"
              % (port, RACINE_WEB))
        try:
            httpd.serve_forever()
        except KeyboardInterrupt:
            print("\nServeur web arrêté.")


if __name__ == "__main__":
    main()
