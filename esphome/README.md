# Passerelle ESPHome du portail CAME ZN7

**Français** | [English](README.en.md)

Firmware ESPHome qui expose la liaison série du connecteur RSE de la carte ZN7
à Home Assistant, par le composant `serial_proxy` (expérimental). L'intégration
[`came_crp`](https://github.com/MaksymGO/ha-came-crp-integration) ouvre ensuite ce port pour dialoguer en CRP.

## Serveur web du module

Page du serveur web intégré (version 3 d'ESPHome, accès protégé par
identifiant et mot de passe) : commandes, état, réglages modifiables,
diagnostic et journal des trames. Adresse MAC du point d'accès masquée.

![Serveur web du module](images/serveur-web.png)

## Dépendances

- **Intégration Home Assistant [came_crp](https://github.com/MaksymGO/ha-came-crp-integration)**
  (HACS), version 0.7.0 utilisée. Elle ouvre le port série exposé par le
  module et fournit le nombre de manœuvres, le défaut en cours et
  l'historique d'erreurs. Le firmware partage le bus avec elle et cale ses
  trames sur son interrogation ; sans elle, il passe en lecture d'entretien
  (état et cellules toutes les 5 s) et les commandes restent possibles.
- **ESPHome 2026.11.2**, avec le composant `serial_proxy` (expérimental).

## Fichiers

- `came-crp.yaml` : module d'essai ESP8266 (ESP8266EX, 4 Mo, adaptateur USB FTDI).
  UART du portail sur GPIO15 (TX, inversé) et GPIO13 (RX), journal sur GPIO2.
- `came-crp-esp32.yaml` : variante ESP32 (DevKit), UART sur GPIO17 (TX, inversé)
  et GPIO16 (RX). Pour un ESP32-C3 SuperMini : GPIO21 et GPIO20.
- `came_crp_commande.h` : ordonnanceur des trames émises par le module sur le
  bus partagé avec [came_crp](https://github.com/MaksymGO/ha-came-crp-integration) (voir « Commandes et lecture d'état » ci-dessous).
- `came_crp_trame.h` : construction des trames CRP (en-tête, somme, CRC-16 A001,
  échappement) et compteur de trame propre au module (départ 0x80).
- `came_crp_affichage.h` : mise en forme lisible (durées, tailles, mémoire,
  signal Wi-Fi).
- `secrets.example.yaml` : modèle à copier en `secrets.yaml` (Wi-Fi, clé de
  chiffrement de l'API `api_cle`, mots de passe). `secrets.yaml` reste local,
  exclu de git.

Câblage côté portail : voir `../raccordement-rse-d1mini.html` (plan détaillé,
option magnétomètre comprise).

## Commandes et lecture d'état (came_crp_commande.h)

Le module partage la liaison CRP avec l'intégration [came_crp](https://github.com/MaksymGO/ha-came-crp-integration), qui interroge la
carte en rafale d'environ 190 ms toutes les 2,0 s (03 01, 03 03, 03 12, 03 13,
puis 03 06 ; registres 20 00 RR toutes les 300 s juste après). Constats qui ont
guidé la conception :

- deux trames collées : la carte ne traite que la dernière (12/12 18:28) ; une
  trame de même compteur que la précédente semble ignorée (un cas, 22:42:19) ;
- serial_proxy ne lit l'UART que si [came_crp](https://github.com/MaksymGO/ha-came-crp-integration) est abonné : sans lui, aucun octet
  reçu n'est vu ;
- réponses souvent livrées en deux morceaux par l'espion `uart: debug` : effet
  très probable de son délai de 10 ms, inférieur à la période de 16 ms de la
  boucle d'ESPHome (et non des pauses de la carte, hypothèse initiale erronée) ;
- liaison CRP de la carte bloquée après une rafale de trames d'arrêt
  (12/12 15:25), débloquée seulement par une coupure d'alimentation.

Fonctionnement (depuis la version 20261212-5) :

1. **Datation à l'octet** : rappel octet par octet de l'UART déclaré dans
   `on_boot` (émission à l'écriture, réception à la lecture), sans le délai de
   l'espion. Trames reconstituées de C2 à C3, puis **contrôlées** (somme
   d'en-tête, CRC-16 A001, adresse de la carte) avant exploitation.
2. **Creux de [came_crp](https://github.com/MaksymGO/ha-came-crp-integration)** : émission seulement quand la dernière requête de
   [came_crp](https://github.com/MaksymGO/ha-came-crp-integration) a reçu sa réponse (même compteur), ligne silencieuse, de 60 ms
   après cette réponse jusqu'à 2,0 s moins la durée du cycle moins 250 ms
   (1300 ms au plus). [came_crp](https://github.com/MaksymGO/ha-came-crp-integration) absent depuis 5 s : 100 ms de silence.
3. **Commandes** (Ouverture, Fermeture, Arrêt, Ouverture piéton) : file d'une
   commande, appui identique ignoré, commande différente prioritaire ; accusé (même compteur et écho) attendu 400 ms, accusé de
   n'importe quel essai accepté ; 3 essais au plus, chacun après une nouvelle
   rafale ; succès aussi sur réponse d'état montrant le mouvement demandé ;
   l'arrêt part aussi sur 100 ms de silence si aucune rafale n'est attendue
   dans les 150 ms.
4. **Compteurs de trame** : dernier compteur de [came_crp](https://github.com/MaksymGO/ha-came-crp-integration) + 0x80 + rang.
5. **Lecture accélérée** (03 01 toutes les 250 ms) pendant les manœuvres et 3 s
   après une commande ; suspendue après 3 lectures sans réponse et au-delà de
   90 s de mouvement ; état « Inconnu » après 10 s sans réponse d'état.
6. **Lecture de secours** : octets non lus depuis 300 ms (personne n'est
   abonné), puis 20 ms : le firmware lit lui-même l'UART.
7. **Lecture d'entretien** sans [came_crp](https://github.com/MaksymGO/ha-came-crp-integration) : état (03 01) et sécurités (03 06) en
   alternance toutes les 5 s.
8. **Cellules** : entrée CX lue dans chaque réponse 03 00 06 ; **surveillance
   rapide** à la demande (interrupteur « Surveillance rapide des cellules »,
   03 06 toutes les 250 ms environ, 5 min au plus, alternée avec l'état en
   manœuvre).
9. **Lecture des réglages** (bouton « Lire les réglages » et 20 s après chaque
   démarrage, 30 registres de CRPServices) et **demande INFORMATION** (bouton
   « Interroger la carte ») par le même ordonnanceur, portail immobile.
10. **Écriture des réglages** (depuis la version 20261213-7) : F2, F12, F19,
   F20, F21, F28, F30, F36, F37 et F38 seulement, par les entités du même nom,
   dans les 60 s qui suivent l'activation de « Autoriser l'écriture des
   réglages ». Portail immobile, état lu après la lecture avant écriture ;
   une seule écriture `21 00 RR VV`, validée uniquement par une relecture.
   Les entités n'affichent que la valeur lue sur la carte (inconnue avant la
   première lecture).
11. **Défaut de la carte** (depuis la version 20261213-8) : réponse
   `03 00 03 EE` lue dans chaque réponse, celles de [came_crp](https://github.com/MaksymGO/ha-came-crp-integration) comprises, codes
   E1 à E18 du manuel (E9 / E10 obstacle en fermeture / ouverture, E11 trop
   d'obstacles). Après un arrêt ou une inversion de marche sans commande du
   module, deux lectures `03 03` (aussitôt, puis 1,5 s après).
12. **Obstacle probable** (depuis la version 20261213-9) : la ZN7 ne signale
   pas un obstacle simple par CRP (essai du 13/12 18:04 : inversion de marche,
   défaut resté à 0). Un arrêt ou une inversion en cours de course qu'aucune
   commande récente du module n'explique, cellules restées libres pendant la
   manœuvre, est publié comme « Obstacle probable ». Un appui sur la
   télécommande pendant une manœuvre laisse la même trace.
13. **Sonde des catégories d'état** (bouton de diagnostic, depuis la version
   20261213-10) : lecture une à une de `03 00` à `03 1F`, portail immobile ;
   charge de chaque réponse publiée dans « Réglage lu ». Résultat du 13/12 :
   seule `03 05` est une catégorie nouvelle (`03 00 05 00 00 01`).
14. **Surveillance d'essai de `03 00` et `03 05`** (interrupteur, 10 min au
   plus, depuis la version 20261213-11) : lecture environ toutes les 0,5 s au
   repos et une lecture sur deux en manœuvre ; chaque changement est publié
   dans « Réglage lu », pour chercher la trace d'un obstacle ou d'un appui sur
   la télécommande.

Entités publiées dans Home Assistant (noms affichés) :

| Groupe | Entités |
|---|---|
| Commandes | Boutons Ouverture, Fermeture, Arrêt, Ouverture piéton ; capteur « Dernière commande » (« envoi en cours », « acceptée, mouvement confirmé », « acceptée, aucun mouvement constaté », « refusée par la carte (code XX) », « sans réponse de la carte après 3 essais ») |
| État | « État » (Ouvert, Fermé, Ouverture partielle, Arrêté, Ouverture en cours, Fermeture en cours, Ouverture piéton en cours, Inconnu) ; « Position » en % (0 fermé, 100 ouvert) ; « Carte portail répond » |
| Sécurité | « Cellules » (Détectée faisceau coupé, Dégagée libre) ; interrupteur « Surveillance rapide des cellules » ; « Défaut de la carte » ; « Obstacle probable » |
| Réglages | Bouton « Lire les réglages » ; capteur « Réglage lu » (un état par registre puis un bilan, résultats d'écriture) ; listes F2, F12 et nombres F19, F20, F21, F28, F30, F36, F37, F38 ; interrupteur « Autoriser l'écriture des réglages » (60 s) |
| Diagnostic | « Version du firmware », « Cause du redémarrage », « En service depuis », « Mémoire disponible » (libre / totale), « Qualité Wi-Fi », « Point d'accès Wi-Fi », « Données envoyées » et « Données reçues » ; boutons « Interroger la carte », « Sonder les catégories d'état », « Redémarrer » ; interrupteurs « Trames vers HA (debug) » (paquets bruts « Dernier paquet ◀ RX / ▶ TX », arrêt par défaut) et « Surveillance 03 00 / 03 05 (essai) » |

Validation hors ligne : bancs C++ (rejeu de captures, réponses simulées) et
simulateur du bus, avant chaque version.

## Historique des versions

Format AAAAMMJJ-n : n-ième firmware flashé ce jour-là. Versions antérieures à
20261212-5 numérotées après coup.

| Version | Flash | Contenu |
|---|---|---|
| 20261213-11 | 13/12 | Interrupteur « Surveillance 03 00 / 03 05 (essai) » (10 min au plus), changements publiés dans « Réglage lu » |
| 20261213-10 | 13/12 | Bouton « Sonder les catégories d'état » (lecture de `03 00` à `03 1F`, portail immobile) : seule `03 05` est nouvelle |
| 20261213-9 | 13/12 | Capteur « Obstacle probable » : arrêt ou inversion de marche qu'aucune commande récente du module n'explique, cellules libres pendant la manœuvre (la ZN7 ne signale pas les obstacles simples, essai du 13/12 18:04) |
| 20261213-8 | 13/12 | Capteur « Défaut de la carte » (réponse 03 00 03, libellés E1 à E18, dont E9 / E10 obstacle et E11) ; deux lectures 03 03 après un arrêt ou une inversion de marche sans commande du module |
| 20261213-7 | 13/12 | Écriture des réglages F2, F12, F19, F20, F21, F28, F30, F36, F37, F38 depuis HA (entités modifiables, interrupteur « Autoriser l'écriture des réglages » valable 60 s) : portail immobile, lecture avant écriture, une seule écriture `21 00 RR VV`, validation par relecture ; lecture des réglages au démarrage ; boutons de test 10 03 et 10 81 retirés ; diagnostic lisible (mémoire libre / totale, éventail du signal Wi-Fi, valeurs brutes masquées ou rangées en bas de page) |
| 20261213-6 | 13/12 | Bouton « Ouverture 10 03 (test) » (commande « opentotal » de CRPServices, reprise par [came_crp](https://github.com/MaksymGO/ha-came-crp-integration) 0.9.0-beta.1), confirmé comme une ouverture ; essai demandé par l'auteur de [came_crp](https://github.com/MaksymGO/ha-came-crp-integration) |
| 20261213-5 | 13/12 | Cellules lues pendant toute manœuvre, quelle qu'en soit l'origine (une lecture 03 06 sur trois, la première dès le début du mouvement) : fausse alerte du 13/12 10:05 |
| 20261213-4 | 13/12 | Surveillance rapide des cellules (interrupteur piloté par HA, 03 06 toutes les 250 ms, 5 min au plus) pour les fermetures automatiques après passage |
| 20261213-3 | 13/12 | Libellés courts (serveur web) : « Trames vers HA (debug) », « Cause du redémarrage » ; cause réelle du redémarrage (OTA, bouton Redémarrer, sinon cause de la puce traduite) |
| 20261213-2 | 13/12 | Interrupteur renommé « Transmettre les trames vers HA (debug) » |
| 20261213-1 | 13/12 | Version affichée en tête du serveur web (section « Firmware 20261213-1 ») |
| 20261212-5 | 12/12 23:56 | Corrections de l'audit : datation à l'octet, contrôle CRC, creux calé sur la réponse à [came_crp](https://github.com/MaksymGO/ha-came-crp-integration), compteurs décalés, accusé de tout essai, arrêt prioritaire, lecture accélérée bornée, lecture de secours et d'entretien sans [came_crp](https://github.com/MaksymGO/ha-came-crp-integration), journal série coupé, publication des trames sur demande ; lecture des réglages ; « Interroger la carte » par l'ordonnanceur ; version publiée |
| 20261212-4 | 12/12 22:49 | Cellules publiées par le module |
| 20261212-3 | 12/12 22:45 | Reconstitution des trames, lecture accélérée de l'état, capteurs État et Position |
| 20261212-2 | 12/12 18:51 | Boutons renommés sans « (test) » |
| 20261212-1 | 12/12 18:39 | Commandes fiabilisées (creux de [came_crp](https://github.com/MaksymGO/ha-came-crp-integration), accusé, 3 essais, confirmation du mouvement), capteur Dernière commande |
| antérieures | 08 au 12/12 | Passerelle serial_proxy, espion de liaison, boutons de test, pont diviseur 1,8 kΩ / 3,3 kΩ (12/12) |

