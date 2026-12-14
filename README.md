# Portail CAME ZN7 en protocole CRP natif, depuis Home Assistant

**Français** | [English](README.en.md)

**Trames CRP émises et décodées directement par un ESP8266 branché sur le
connecteur RSE de la carte : ni carte 002RSE, ni passerelle RS485, ni relais
sur les contacts secs, ni cloud CAME.**

Le module Wemos D1 mini (ESP8266) sous ESPHome dialogue lui-même avec la carte
ZN7 : il construit et contrôle les trames (somme, CRC-16), envoie les commandes
dans les silences du bus, lit l'état, la position, les cellules, les défauts et
les réglages, et écrit certains réglages avec validation par relecture.

> [!IMPORTANT]
> Le module partage la liaison avec l'intégration
> [came_crp](https://github.com/MaksymGO/ha-came-crp-integration), qui y accède
> au travers du composant `serial_proxy`.

## Sommaire

- [Architecture](#architecture)
- [Câblage](#câblage)
- [Firmware ESPHome](#firmware-esphome)
- [Home Assistant](#home-assistant)
- [Protocole CRP observé sur la ZN7](#protocole-crp-observé-sur-la-zn7)
- [Mise en service](#mise-en-service)
- [Contenu du dépôt](#contenu-du-dépôt)
- [Remerciements](#remerciements)
- [Licence](#licence)
- [Avertissement](#avertissement)

## Architecture

```
Carte ZN7 ── connecteur RSE (UART 38400 8N1, 5 V) ── plaque d'interface ── D1 mini (ESPHome)
                                                                              │ Wi-Fi, API chiffrée
                                                                              ▼
                                                    Home Assistant : intégration came_crp
                                                    + entités publiées par le firmware
```

Le bus CRP est partagé : [came_crp](https://github.com/MaksymGO/ha-came-crp-integration) interroge la carte toutes les 2 s environ,
et le firmware glisse ses propres trames (commandes, lectures rapides) dans
les silences de cette interrogation.

## Câblage

![Câblage du connecteur RSE vers le D1 mini](raccordement-avec-magnetometre.png)

Liaison directe, sans carte 002RSE, sur le connecteur Micro-MaTch 8 contacts :

| Contact RSE | Raccordement |
|---|---|
| TX carte (5 V) | R1 1,8 kΩ en série, R2 3,3 kΩ vers la masse, point milieu sur D7 (GPIO13, RX) : 3,2 V au repos |
| RX carte | Drain d'un MOSFET 2N7000 (tirage 10 kΩ vers 5 V déjà présent sur la carte), source à la masse, grille pilotée par D8 (GPIO15, TX) au travers de R3 4,7 kΩ ; émission inversée dans ESPHome |
| VCC 5 V | Broche 5V du D1 mini |
| GND | Broche G du D1 mini (masse commune avec R2 et la source du MOSFET) |
| nc, DE, A, B | Non raccordés |

Un pont 10 kΩ / 20 kΩ n'a pas fonctionné : les réponses de la carte
n'atteignaient pas D7. Le magnétomètre GY-271 en pointillés est une option
prévue, non réalisée.

Plans détaillés : [`raccordement-rse-d1mini.html`](raccordement-rse-d1mini.html)
et la version anglaise
[`english/zn7-rse-d1mini-wiring.html`](english/zn7-rse-d1mini-wiring.html).

Fiche Micro-MaTch soudée sur la plaque d'interface, vue côté contacts : chaque
contact porte le nom de la broche de la carte ZN7 qui lui fait face une fois
la fiche branchée (rangée du haut côté plaque d'interface).

![Fiche Micro-MaTch vue côté contacts, nom des broches](images/fiche-rse-contacts.png)

## Firmware ESPHome

Configuration principale : [`esphome/came-crp.yaml`](esphome/came-crp.yaml)
(D1 mini) ; variante ESP32 : [`esphome/came-crp-esp32.yaml`](esphome/came-crp-esp32.yaml).
Détail complet et historique des versions : [`esphome/README.md`](esphome/README.md).

Fonctions principales :

- **Passerelle `serial_proxy`** vers [came_crp](https://github.com/MaksymGO/ha-came-crp-integration), qui garde la main sur le
  nombre de manœuvres, le défaut en cours et l'historique d'erreurs.
- **Ordonnanceur de commandes** (ouverture, fermeture, arrêt, ouverture
  partielle) : émission dans les creux de [came_crp](https://github.com/MaksymGO/ha-came-crp-integration), trames contrôlées (somme
  d'en-tête, CRC-16 A001, adresse), compteurs de trame propres, accusé
  attendu, 3 essais au plus, confirmation par le mouvement, arrêt prioritaire.
- **État et position** lus toutes les 250 ms pendant les manœuvres.
- **Cellules** (entrée CX) lues pendant chaque manœuvre, surveillance rapide
  à la demande.
- **Lecture des réglages** de la carte (30 fonctions) au démarrage et sur
  bouton.
- **Écriture de réglages** limitée à une liste blanche (F2, F12, F19, F20,
  F21, F28, F30, F36, F37, F38), autorisée 60 s après activation d'un
  interrupteur, portail immobile, validée uniquement par une relecture.
- **Défaut de la carte** (codes E1 à E18) et **obstacle probable** : la ZN7
  inverse sa marche sur un obstacle sans signaler d'erreur ; un arrêt ou une
  inversion qu'aucune commande n'explique, cellules libres, est donc publié
  comme obstacle probable.
- **Diagnostic lisible** : durées, mémoire libre / totale, qualité du
  signal Wi-Fi, cause du dernier redémarrage, publication des trames brutes
  sur demande.

## Home Assistant

Tableau de bord du portail : état, position, cellules, commandes, réglages
des automatismes d'arrivée et de départ, et état de la carte ZN7 (défaut en
cours, liaison, nombre de manœuvres, dernières erreurs) remontés par
[came_crp](https://github.com/MaksymGO/ha-came-crp-integration).

![Tableau de bord Home Assistant du portail](images/ha-tableau-de-bord.png)

Vue de diagnostic : santé du module, qualité du signal Wi-Fi, durée des
manœuvres complètes, trames CRP brutes (mode debug) et réglages de la carte
lus en lecture seule.

![Vue de diagnostic Home Assistant](images/ha-diagnostic.png)

Réglages de la carte lus par le firmware (fonctions F1 à F71) :

![Réglages de la carte ZN7 lus par le firmware](images/ha-reglages-carte.png)

L'adresse IP du module et l'identifiant du point d'accès Wi-Fi ont été
masqués.

## Protocole CRP observé sur la ZN7

Carte testée : ZN7, logiciel 2.6.4.

- **Trame** : `C2 | E0 00 13 05 01 adr cpt somme | L+1 L charge | CRC16 | C3`,
  CRC-16 polynôme A001 en gros-boutiste, échappement par `DB`.
- **Commandes** : `10 02` et `10 03` ouverture totale, `10 05` fermeture,
  `10 04` ouverture partielle, `01` arrêt. `10 81` est acquitté mais ignoré :
  un accusé ne prouve donc pas l'exécution.
- **État** `03 00 01 SS PP` : SS vaut 10 ouvert, 11 fermé, 12 partiellement
  ouvert, 13 arrêté, 20 ouverture, 21 fermeture ; PP est la position en %
  (0x64 = ouvert).
- **Sécurités** `03 00 06 WW RR BB` : bit 1 de WW = cellules CX coupées.
- **Registres** : lecture `20 00 RR`, écriture `21 00 RR VV` (réponse
  `03 02 21 00`). Le registre 2 (F2) contient un code interne : 0, 2, 3, 4, 5,
  8, 9 pour désactivé, C1, C2, C3, C4, C7, C8.
- **Comportement du bus** : de deux trames collées, seule la dernière est
  traitée ; une rafale de trames d'arrêt a déjà bloqué la liaison CRP de la
  carte jusqu'à une coupure d'alimentation.

## Mise en service

1. Copier `esphome/secrets.example.yaml` en `esphome/secrets.yaml` et
   renseigner les valeurs (ce fichier est exclu de git).
2. Compiler et flasher : `esphome run esphome/came-crp.yaml`.
3. Ajouter le module dans Home Assistant (intégration ESPHome), puis installer
   [came_crp](https://github.com/MaksymGO/ha-came-crp-integration) et la configurer sur le port série « Bus CRP portail », 38400
   bauds, adresse 1.

## Contenu du dépôt

| Chemin | Contenu |
|---|---|
| `esphome/` | Firmware ESPHome (YAML et en-têtes C++), modèle de secrets, README technique |
| `raccordement-rse-d1mini.html`, `raccordement-avec-magnetometre.png` | Plan de câblage (français) |
| `images/` | Photo de la fiche RSE avec le nom des broches, captures Home Assistant |
| `english/` | Plan de câblage en anglais (HTML et images) |
| `LICENSE` | Licence MIT |

## Remerciements

- **goblinmaks** ([MaksymGO](https://github.com/MaksymGO)), auteur de
  l'intégration [came_crp](https://github.com/MaksymGO/ha-came-crp-integration),
  sans laquelle ce projet n'existerait pas, et pour ses échanges sur le
  [sujet du forum Home Assistant](https://community.home-assistant.io/t/came-za3-gate-controller-with-esphome/196749).
- **Barus93**, pour le brochage annoté du connecteur RSE et le montage du pont
  diviseur (1,8 kΩ / 3,3 kΩ) partagés sur ce même sujet.

## Licence

Code et documentation sous licence MIT (voir [`LICENSE`](LICENSE)). Aucun
document, firmware ni fichier de données de CAME n'est redistribué ici.

## Avertissement

> [!IMPORTANT]
> Projet personnel/amateur, sans lien avec CAME. Les réglages de la carte
> touchent à la sécurité du portail (forces, cellules, inversion sur
> obstacle) : toute modification est faite sous la seule responsabilité de
> l'installateur.
