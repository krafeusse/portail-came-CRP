#pragma once
// Ordonnanceur des trames émises par le module sur le bus CRP, partagé avec
// l'intégration came_crp de Home Assistant (via serial_proxy).
//
// Constats qui ont guidé la conception :
//  - deux trames collées : la carte ZN7 ne traite que la dernière (12/12
//    18:28) ; une trame de même compteur que la précédente semble ignorée
//    (12/12 22:42:19, un cas observé) ;
//  - came_crp interroge la carte en rafale d'environ 190 ms toutes les 2,0 s
//    (03 01, 03 03, 03 12, 03 13, puis 03 06 en dernier ; registres 20 00 RR
//    toutes les 300 s juste après) ;
//  - les réponses arrivent souvent en deux morceaux : très probablement un
//    effet de l'espion `uart: debug` (délai de 10 ms inférieur à la période
//    de 16 ms de la boucle d'ESPHome), et non des pauses de la carte ;
//  - serial_proxy ne lit l'UART que si un client (came_crp) est abonné : sans
//    lui, aucun octet reçu n'est vu ;
//  - la liaison CRP de la carte s'est bloquée le 12/12 à 15:25 après une
//    rafale de trames d'arrêt superposées aux requêtes de came_crp.
//
// Principe :
//  1. Chaque octet est daté au moment où il passe sur l'UART (rappel octet
//     par octet de l'UART : à l'écriture pour l'émission, à la lecture pour
//     la réception), sans le délai de l'espion.
//  2. Trames reçues reconstituées de C2 à C3, puis contrôlées (somme d'en-tête,
//     CRC-16 A001, adresse de la carte) avant exploitation.
//  3. Émission dans un creux de came_crp : seulement quand la dernière requête
//     de came_crp a reçu sa réponse (même compteur), ligne silencieuse, à
//     partir de 60 ms après cette réponse et jusqu'à 2,0 s moins la durée du
//     cycle en cours moins 250 ms (1300 ms au plus) : Home Assistant relance
//     came_crp environ 2 s après le début du cycle, plus tôt que prévu après
//     un cycle allongé (lecture des registres, réponse manquée). Valable avec
//     ou sans réponse 03 06. came_crp absent depuis 5 s : 100 ms de silence.
//  4. Commandes : file d'une commande ; appui identique ignoré, commande
//     différente prioritaire ; accusé de réception (même compteur et écho de
//     la commande) attendu 400 ms, l'accusé de n'importe quel essai étant
//     accepté ; 3 essais au plus, chacun après une nouvelle rafale ; succès
//     aussi si une réponse d'état montre le mouvement demandé.
//     L'arrêt part aussi sur 100 ms de silence si aucune rafale n'est attendue
//     dans les 150 ms.
//  5. Compteurs de trame du module : dernier compteur de came_crp + 0x80 +
//     rang, donc jamais égal à celui de came_crp ni à la trame précédente
//    .
//  6. Lecture accélérée de l'état (03 01, toutes les 250 ms) pendant les
//     manœuvres et 3 s après une commande ; suspendue après 3 lectures sans
//     réponse d'état, et au-delà de 90 s de mouvement continu ; état publié
//     « Inconnu » après 10 s sans réponse d'état.
//  7. Lecture de secours de l'UART quand personne ne la lit (octets en
//     attente depuis 300 ms, puis 20 ms une fois l'absence d'abonné établie) :
//     le module reste informé sans came_crp.
//  7 bis. Lecture d'entretien quand came_crp est absent depuis 5 s : le module
//     interroge lui-même la carte toutes les 5 s, en alternant l'état (03 01)
//     et les entrées de sécurité (03 06), pour que l'état publié reste connu.
//  8. Cellules : entrée CX lue dans chaque réponse 03 00 06 WW RR BB (bit 1 de
//     WW à 1 : faisceau coupé, test du 12/12 18:28).
//  8 bis. Surveillance rapide des cellules, à la demande de Home Assistant
//     (départ et arrivée automatiques : fermeture après le passage de la
//     voiture) : lecture 03 06 toutes les 250 ms environ, dans les creux,
//     pendant 5 min au plus ; en manœuvre, alternance avec la lecture d'état.
//  8 ter. Cellules pendant toute manœuvre, quelle qu'en soit l'origine
//     (télécommande, Home Assistant, automatisme) : une lecture 03 06 sur
//     trois dans la lecture accélérée, la première dès le début du mouvement
//     (fausse alerte du 13/12 10:05 : cellules connues seulement toutes les
//     2 s au démarrage d'une fermeture lancée à la télécommande).
//  9. Lecture des réglages et demande INFORMATION (03 10) à la demande,
//     portail immobile, par le même ordonnanceur ; lecture automatique des
//     réglages au démarrage du module.
// 10. Écriture d'un réglage (demandée par Home Assistant), limitée à une liste
//     blanche (F2, F12, F19, F20, F21, F28, F30, F36, F37, F38), seulement
//     dans les 60 s qui suivent l'activation de « Autoriser l'écriture des
//     réglages », portail immobile (état lu après la lecture avant écriture)
//     et sans commande en cours, dans les creux de came_crp :
//     lecture avant écriture (valeur et plage données par la carte), une
//     seule écriture « 21 00 RR VV » (format de came_crp, jamais répétée),
//     puis relecture. Seule la relecture valide l'écriture : l'accusé ne
//     prouve rien (10 81 acquitté puis ignoré, essai du 13/12 16:15).
// 11. Défaut en cours de la carte (réponse 03 00 03 EE, codes E1 à E18 du
//     manuel, dont E9 / E10 obstacle en fermeture / ouverture et E11 trop
//     d'obstacles) lu dans chaque réponse, celles des requêtes de came_crp
//     comprises. Arrêt ou inversion de marche sans commande du module dans
//     les 3 s : deux lectures 03 03 du module (aussitôt, puis 1,5 s après),
//     pour attraper un code d'obstacle bref.
// 12. Obstacle probable : la ZN7 ne signale pas un obstacle simple par CRP
//     (essai du 13/12 18:04 : inversion de marche, défaut resté à 0). Une
//     inversion ou un arrêt en cours de course qu'aucune commande récente du
//     module n'explique, sans coupure des cellules pendant la manœuvre, est
//     publié comme « Obstacle probable » (un appui sur la télécommande donne
//     la même trace).
// 13. Sonde des catégories d'état (bouton, diagnostic) : lecture une à une de
//     03 00 à 03 1F (requête « lire l'état », sans action), portail immobile,
//     dans les creux de came_crp, réponse attendue 400 ms, 2 essais ; charge
//     de chaque réponse publiée dans « Réglage lu » (« Sonde 03 05 : … »).
// 14. Surveillance d'essai des catégories 03 00 et 03 05 (interrupteur, 10 min
//     au plus) : lecture environ toutes les 0,5 s au repos, et une lecture
//     sur deux pendant les manœuvres ; chaque changement est publié dans
//     « Réglage lu » (« 03 05 : 00 00 01 -> 00 00 03 ») pour chercher la trace
//     d'un obstacle ou d'un appui sur la télécommande.
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>
#include <initializer_list>
#include "came_crp_trame.h"

namespace cmd_crp {

enum Etat : uint8_t { LIBRE, ATTENTE_FENETRE, ATTENTE_ACCUSE, ATTENTE_MOUVEMENT };

// Réglages (millisecondes)
static const uint32_t DELAI_APRES_RAFALE_MIN = 60;     // marge après la réponse 03 06
static const uint32_t FENETRE_APRES_RAFALE = 1300;     // fin de la fenêtre après 03 06
static const uint32_t CAME_INACTIF = 5000;             // aucune trame de came_crp depuis : absent
static const uint32_t SILENCE_SANS_CAME = 100;         // silence requis quand came_crp est absent
static const uint32_t ATTENTE_FENETRE_MAX = 5000;      // émission forcée (avec silence) au-delà
static const uint32_t DELAI_ACCUSE = 400;              // attente de l'accusé de réception
static const uint32_t DELAI_MOUVEMENT = 5000;          // attente du changement d'état
static const uint32_t ESPACEMENT_MIN = 250;            // entre deux trames du module
static const uint8_t ESSAIS_MAX = 3;
static const uint32_t PERIODE_LECTURE = 250;           // entre deux lectures 03 01 du module
static const uint32_t LECTURE_APRES_COMMANDE = 3000;   // lecture forcée après une commande
static const uint8_t LECTURES_SANS_REPONSE_MAX = 3;    // suspension de la lecture accélérée
static const uint32_t MOUVEMENT_MAX = 90000;           // lecture accélérée : 90 s au plus
static const uint32_t ETAT_PERIME = 10000;             // état « Inconnu » sans réponse depuis
static const uint32_t PERIODE_CAME = 2000;             // rythme mesuré de came_crp
static const uint32_t MARGE_AVANT_RAFALE = 250;        // aucune trame juste avant une rafale
static const uint32_t SILENCE_DEBUT_RAFALE = 300;      // silence qui précède une rafale
static const uint32_t ARRET_MARGE_RAFALE = 150;        // arrêt hors creux : rafale à plus de 150 ms
static const uint32_t SECOURS_PREMIER = 300;           // octets non lus depuis : personne ne lit
static const uint32_t SECOURS_ETABLI = 20;             // délai une fois l'absence d'abonné établie
static const uint32_t DELAI_REPONSE_REGISTRE = 400;
static const uint32_t ENTRETIEN_SANS_CAME = 5000;      // lecture d'entretien sans came_crp
static const uint32_t SURVEILLANCE_MAX = 300000;       // surveillance rapide des cellules : 5 min au plus
static const uint8_t CELLULES_UNE_SUR = 3;             // en manœuvre : une lecture 03 06 sur trois
static const uint32_t ECRITURE_MAX = 60000;            // écriture d'un réglage : abandon au-delà
static const uint32_t AUTORISATION_ECRITURE = 60000;   // autorisation d'écrire : coupée seule après
static const uint32_t COMMANDE_RECENTE = 3000;         // arrêt ou inversion attribué à une commande du module
static const uint32_t ECART_LECTURES_DEFAUT = 1500;    // entre les deux lectures 03 03 après un arrêt inattendu
static const uint8_t SONDE_DERNIERE = 0x1F;            // sonde des catégories d'état : 03 00 à 03 1F
static const uint32_t SURV_CATEGORIES_MAX = 600000;    // surveillance 03 00 / 03 05 : 10 min au plus
static const uint32_t SURV_CATEGORIES_PERIODE = 500;   // au repos : une lecture toutes les 500 ms

// Registres de la ZN7 (CRPServices_data_2.8.3.xml, classe 1, carte 2) avec le
// libellé de la fonction correspondante du manuel
struct RegistreZN7 { uint8_t numero; const char *libelle; };
static const RegistreZN7 REGISTRES_ZN7[] = {
  {1, "Arrêt total"}, {2, "Entrée CX"}, {3, "Entrée CY"}, {5, "Test sécurité"},
  {6, "Action maintenue"}, {7, "Commande 2-7"}, {8, "Commande 2-3P"},
  {9, "Obstacle moteur arrêté"}, {10, "Voyant portail ouvert"}, {11, "Encodeur"},
  {12, "Départ ralenti"}, {14, "Type de capteur"}, {18, "Lampe supplémentaire"},
  {19, "Fermeture automatique (s)"}, {20, "Fermeture auto. après partielle (s)"},
  {21, "Préclignotement (s)"}, {28, "Vitesse de course (%)"},
  {30, "Vitesse de ralentissement (%)"}, {34, "Sensibilité course (%)"},
  {35, "Sensibilité ralentissement (%)"}, {36, "Ouverture partielle (%)"},
  {37, "Ralentissement ouverture (%)"}, {38, "Ralentissement fermeture (%)"},
  {54, "Sens d'ouverture"}, {65, "RIO ED T1"}, {66, "RIO ED T2"}, {67, "RIO PH T1"},
  {68, "RIO PH T2"}, {71, "Temps ouverture partielle"}, {76, "Type de décodage"},
};
static const uint8_t NB_REGISTRES_ZN7 = sizeof(REGISTRES_ZN7) / sizeof(REGISTRES_ZN7[0]);

// Registres modifiables depuis Home Assistant (choix de l'utilisateur du
// 13/12) : réglages de confort et entrée CX. Restent en lecture seule les
// réglages de sécurité ou de fonctionnement de base (F1, F3, F5 à F11, F14,
// F34, F35, F54, F76…).
static const uint8_t REGISTRES_MODIFIABLES[] = {2, 12, 19, 20, 21, 28, 30, 36, 37, 38};

inline bool registre_modifiable(uint8_t numero) {
  for (uint8_t r : REGISTRES_MODIFIABLES) if (r == numero) return true;
  return false;
}

// Valeur admise avant même la lecture de la plage : pour l'entrée CX (F2),
// seuls les codes de la table CRPServices (ControlItem 23) : 0 désactivée,
// 2 C1, 3 C2, 4 C3, 5 C4, 8 C7, 9 C8
inline bool valeur_admise(uint8_t numero, uint8_t valeur) {
  if (numero == 2) return valeur == 0 || valeur == 2 || valeur == 3 || valeur == 4 || valeur == 5 || valeur == 8 || valeur == 9;
  return true;
}

// Libellé de la fonction d'un registre (table ci-dessus), « ? » si inconnu
inline const char *libelle_registre(uint8_t numero) {
  for (const auto &r : REGISTRES_ZN7) if (r.numero == numero) return r.libelle;
  return "?";
}

// Libellé d'un défaut de la carte (manuel FA01718, « Messages d'erreur et
// avertissement »), mêmes numéros que les GateError de CRPServices
inline std::string libelle_defaut(int code) {
  switch (code) {
    case -1: return "Inconnu";
    case 0: return "Aucun";
    case 1: return "E1 apprentissage interrompu (arrêt)";
    case 2: return "E2 erreur de réglage";
    case 3: return "E3 rupture encodeur";
    case 4: return "E4 test des sécurités échoué";
    case 7: return "E7 temps de fonctionnement dépassé";
    case 9: return "E9 obstacle pendant la fermeture";
    case 10: return "E10 obstacle pendant l'ouverture";
    case 11: return "E11 trop d'obstacles consécutifs";
    case 13: return "E13 butées de fin de course ouvertes";
    case 14: return "E14 erreur de communication série";
    case 15: return "E15 émetteur incompatible";
    case 17: return "E17 système sans fil muet";
    case 18: return "E18 système sans fil non configuré";
    default: {
      char m[8];
      snprintf(m, sizeof(m), "E%d", code);
      return m;
    }
  }
}

// Étapes de l'écriture d'un réglage
enum EtapeEcriture : uint8_t { ECR_AUCUNE, ECR_LECTURE_AVANT, ECR_ECRITURE, ECR_RELECTURE };

// État partagé (une seule instance dans le module)
struct Contexte {
  uint8_t adresse = 1;          // adresse CRP de la carte (F56)
  // Commande en cours
  Etat etat = LIBRE;
  uint8_t commande[2] = {0, 0};
  uint8_t longueur = 0;
  std::string nom;
  uint8_t essais = 0;
  uint8_t compteur_attendu = 0;             // compteur du dernier essai
  uint8_t compteurs_essais[ESSAIS_MAX] = {0, 0, 0};
  uint32_t t_attente = 0;       // début de l'attente d'un creux
  uint32_t t_envoi = 0;         // émission du dernier essai
  uint32_t t_accuse = 0;        // réception de l'accusé
  uint32_t rafale_essai = 0;    // début de rafale de référence lors du dernier essai
  uint32_t t_commande = 0;      // dernière commande émise (lecture forcée ensuite)
  bool commande_emise = false;
  // Trames émises par le module
  uint32_t t_dernier_envoi = 0;
  bool deja_envoye = false;
  bool trame_module_attendue = false;  // prochaine trame émise : celle du module
  bool derniere_trame_lecture = false; // dernière trame émise : lecture (pas commande)
  uint8_t derniere_trame_type = 0;     // 0 commande, 1 état, 2 réglage, 3 information
  uint8_t rang_module = 0;             // rang de la trame du module depuis came_crp
  uint32_t lectures = 0;               // lectures d'état émises par le module
  // Activité du bus (horodatage à l'octet)
  uint32_t dernier_tx = 0;      // dernier octet émis (came_crp ou module)
  uint32_t dernier_rx = 0;      // dernier octet reçu de la carte
  uint32_t fin_rafale = 0;      // dernière réponse 03 06 complète
  bool rafale_vue = false;
  uint32_t debut_rafale = 0;    // première trame de la dernière rafale de came_crp
  bool debut_rafale_vu = false;
  uint32_t t_derniere_trame_came = 0;  // début de la dernière trame de came_crp
  bool came_vu = false;
  int dernier_compteur_came = -1;      // compteur de la dernière trame de came_crp
  uint32_t t_reponse_came = 0;         // réponse à la dernière requête de came_crp
  bool reponse_came_vue = false;
  // Trames en cours de reconstitution
  std::vector<uint8_t> tampon_rx;
  bool dans_trame = false;
  std::vector<uint8_t> tampon_tx;
  bool dans_trame_tx = false;
  bool trame_tx_module = false;
  uint32_t trames_invalides = 0;       // trames reçues rejetées (somme, CRC, adresse)
  // État du portail
  int dernier_etat = -1;        // dernier code SS de 03 00 01 (-1 inconnu)
  int derniere_position = -1;   // dernier octet PP de 03 00 01
  uint32_t t_dernier_etat = 0;  // réception de la dernière réponse d'état
  bool etat_neuf = false;       // état à publier
  bool en_mouvement = false;
  uint32_t t_debut_mouvement = 0;
  uint8_t lectures_sans_reponse = 0;
  bool lecture_suspendue = false;
  // Cellules
  int cellules = -1;            // entrée CX : 1 faisceau coupé, 0 libre, -1 inconnu
  bool cellules_neuves = false;
  // Lecture de secours sans abonné
  bool octets_en_attente = false;
  uint32_t t_octets_en_attente = 0;
  bool sans_abonne = false;
  // Lecture des réglages et demande INFORMATION
  bool reglages_actifs = false;
  uint8_t reglage_index = 0;
  uint8_t reglage_essais = 0;
  bool reglage_attente = false;
  uint8_t reglage_compteur = 0;
  uint32_t reglage_t_envoi = 0;
  uint8_t reglages_lus = 0, reglages_refuses = 0, reglages_muets = 0;
  bool information_demandee = false;
  // Écriture d'un réglage, validée par relecture
  EtapeEcriture ecr_etape = ECR_AUCUNE;
  uint8_t ecr_registre = 0;
  uint8_t ecr_valeur = 0;
  uint8_t ecr_essais = 0;          // essais de la lecture en cours (2 au plus)
  bool ecr_attente = false;        // réponse attendue à la dernière trame
  uint8_t ecr_compteur = 0;
  uint32_t ecr_t_envoi = 0;
  uint32_t ecr_t_debut = 0;
  int ecr_reponse = -1;            // réponse à l'écriture : -1 aucune, sinon octet d'état
  std::string ecr_reponse_brute;   // charge de la réponse à l'écriture (journal)
  uint32_t ecr_t_lecture = 0;      // réponse à la lecture avant écriture
  bool ecr_trame_envoyee = false;  // trame d'écriture partie (résultat inconnu si abandon)
  // Autorisation d'écrire (interrupteur de Home Assistant), coupée seule après 60 s
  bool ecriture_autorisee = false;
  uint32_t t_autorisation = 0;
  // Défaut en cours de la carte (03 00 03 EE) : -1 inconnu, 0 aucun
  int defaut = -1;
  bool defaut_neuf = false;
  uint8_t lectures_defaut = 0;     // lectures 03 03 à faire après un arrêt ou une inversion inattendus
  uint32_t t_lecture_defaut = 0;   // échéance de la prochaine de ces lectures
  // Obstacle probable (arrêt ou inversion inexpliqués, cellules libres)
  bool cellules_coupees_manoeuvre = false;  // faisceau vu coupé depuis le début du mouvement
  uint16_t obstacles_probables = 0;
  std::string obstacle_probable;            // dernier message, publié s'il est neuf
  bool obstacle_neuf = false;
  // Sonde des catégories d'état 03 00 à 03 1F
  bool sonde_active = false;
  uint8_t sonde_categorie = 0;
  uint8_t sonde_essais = 0;
  bool sonde_attente = false;
  uint8_t sonde_compteur = 0;
  uint32_t sonde_t_envoi = 0;
  uint8_t sonde_reponses = 0, sonde_muettes = 0;
  // Surveillance d'essai des catégories 03 00 et 03 05
  bool surv_categories = false;
  uint32_t t_surv_categories = 0;
  uint32_t t_derniere_surv = 0;
  uint8_t rang_surv = 0;                 // alternance 03 05 / 03 00, et état / catégories en manœuvre
  std::string valeur_03_00, valeur_03_05; // dernière charge lue (après 03 00 NN)
  // Valeurs de registre lues (registre, valeur), à publier dans les entités
  std::vector<std::pair<uint8_t, uint8_t>> valeurs_lues;
  // Surveillance rapide des cellules (demandée par Home Assistant)
  bool surveillance = false;
  uint32_t t_debut_surveillance = 0;
  bool alterner_cellules = false;   // en manœuvre : prochaine lecture 03 06 plutôt que 03 01
  uint8_t rang_lecture_manoeuvre = 0;  // sans surveillance : rang de la lecture dans la manœuvre
  // Lecture d'entretien sans came_crp
  uint32_t t_entretien = 0;
  bool entretien_etat = true;   // prochaine lecture d'entretien : 03 01 (sinon 03 06)
  // Messages à publier par le firmware (dans l'ordre)
  std::vector<std::string> messages_commande;
  std::vector<std::string> messages_reglages;
};

inline Contexte &ctx() {
  static Contexte c;
  return c;
}

// Retire l'échappement CRP (DB D2 -> C2, DB D3 -> C3, DB DD -> DB)
inline std::vector<uint8_t> desechapper(const std::vector<uint8_t> &brut) {
  std::vector<uint8_t> sortie;
  sortie.reserve(brut.size());
  for (size_t i = 0; i < brut.size(); i++) {
    if (brut[i] == 0xDB && i + 1 < brut.size()) {
      uint8_t s = brut[i + 1];
      sortie.push_back(s == 0xD2 ? 0xC2 : s == 0xD3 ? 0xC3 : s == 0xDD ? 0xDB : s);
      i++;
    } else {
      sortie.push_back(brut[i]);
    }
  }
  return sortie;
}

// Contrôle d'une trame reçue désechappée (C2 … C3) : somme d'en-tête nulle sur
// les 8 octets après C2, CRC-16 A001 (initialisé à 0, poids fort d'abord) sur
// les octets entre C2 et le CRC, source = carte d'adresse « adresse »
inline bool trame_valide(const std::vector<uint8_t> &u, uint8_t adresse) {
  if (u.size() < 14 || u.front() != 0xC2 || u.back() != 0xC3) return false;
  uint8_t somme = 0;
  for (size_t i = 1; i <= 8; i++) somme += u[i];
  if (somme != 0) return false;
  uint16_t crc = 0;
  for (size_t i = 1; i + 3 < u.size(); i++) {
    crc ^= u[i];
    for (int b = 0; b < 8; b++) crc = (crc & 1) ? (crc >> 1) ^ 0xA001 : (crc >> 1);
  }
  if (u[u.size() - 3] != (crc >> 8) || u[u.size() - 2] != (crc & 0xFF)) return false;
  return u[1] == 0x60 && u[3] == 0x01 && u[4] == adresse && u[5] == 0x13 && u[6] == 0x05;
}

// Compteur de la prochaine trame du module : dernier compteur de came_crp +
// 0x80 + rang (jamais égal au compteur de came_crp ni à celui de la trame
// précédente du module)
inline uint8_t compteur_module(Contexte &c) {
  const uint8_t base = c.dernier_compteur_came >= 0 ? (uint8_t) (c.dernier_compteur_came + 0x80) : 0x80;
  const uint8_t valeur = (uint8_t) (base + c.rang_module);
  c.rang_module = (uint8_t) ((c.rang_module + 1) & 0x3F);
  return valeur;
}

// Vrai si le code d'état SS confirme la commande demandée
inline bool mouvement_confirme(const Contexte &c, int ss) {
  if (c.commande[0] == 0x01) return ss != 0x20 && ss != 0x21 && ss != 0x22;  // arrêt : plus en mouvement
  if (c.commande[0] == 0x10 && c.commande[1] == 0x02) return ss == 0x20 || ss == 0x10;  // ouverture
  if (c.commande[0] == 0x10 && c.commande[1] == 0x05) return ss == 0x21 || ss == 0x11;  // fermeture
  if (c.commande[0] == 0x10 && c.commande[1] == 0x04)                                     // piéton
    return ss == 0x20 || ss == 0x22 || ss == 0x12;
  return true;
}

// Vrai si une commande récente du module (3 s) explique le nouvel état SS
inline bool commande_explique(const Contexte &c, int ss, uint32_t maintenant) {
  if (!c.commande_emise || (maintenant - c.t_commande) >= COMMANDE_RECENTE) return false;
  if (c.commande[0] == 0x01) return ss == 0x13;                                   // arrêt
  if (c.commande[0] == 0x10 && (c.commande[1] == 0x02 || c.commande[1] == 0x04))  // ouvertures
    return ss == 0x20 || ss == 0x22;
  if (c.commande[0] == 0x10 && c.commande[1] == 0x05) return ss == 0x21;          // fermeture
  return false;
}

// Arrêt : seule la commande 01 arrête la ZN7 (10 81 acquitté mais ignoré, 13/12)
inline bool est_arret(const Contexte &c) { return c.commande[0] == 0x01; }

// Demande d'une commande (appui sur un bouton). Retourne le message à publier,
// ou une chaîne vide si l'appui est ignoré (même commande déjà en cours).
inline std::string demander(std::initializer_list<uint8_t> commande, const char *nom, uint32_t maintenant) {
  Contexte &c = ctx();
  uint8_t nouvelle[2] = {0, 0};
  uint8_t longueur = 0;
  for (auto o : commande) if (longueur < 2) nouvelle[longueur++] = o;
  if (c.etat != LIBRE && longueur == c.longueur && nouvelle[0] == c.commande[0] &&
      (longueur == 1 || nouvelle[1] == c.commande[1]))
    return "";
  c.longueur = longueur;
  c.commande[0] = nouvelle[0];
  c.commande[1] = nouvelle[1];
  c.nom = nom;
  c.essais = 0;
  c.etat = ATTENTE_FENETRE;
  c.t_attente = maintenant;
  return c.nom + " : envoi en cours";
}

// Demande de lecture de tous les réglages (bouton)
inline void demander_reglages() {
  Contexte &c = ctx();
  if (c.reglages_actifs || c.ecr_etape != ECR_AUCUNE) return;
  c.reglages_actifs = true;
  c.reglage_index = 0;
  c.reglage_essais = 0;
  c.reglage_attente = false;
  c.reglages_lus = c.reglages_refuses = c.reglages_muets = 0;
  c.messages_reglages.push_back("Lecture des réglages : démarrage");
}

// Sonde des catégories d'état (bouton) : refusée pendant une lecture ou une
// écriture des réglages
inline void demander_sonde() {
  Contexte &c = ctx();
  if (c.sonde_active || c.reglages_actifs || c.ecr_etape != ECR_AUCUNE) return;
  c.sonde_active = true;
  c.sonde_categorie = 0;
  c.sonde_essais = 0;
  c.sonde_attente = false;
  c.sonde_reponses = c.sonde_muettes = 0;
  c.messages_reglages.push_back("Sonde des catégories d'état : démarrage");
}
// Passe à la catégorie suivante ; bilan après la dernière
inline void sonde_suivante(Contexte &c) {
  c.sonde_attente = false;
  c.sonde_essais = 0;
  if (c.sonde_categorie >= SONDE_DERNIERE) {
    c.sonde_active = false;
    char m[100];
    snprintf(m, sizeof(m), "Sonde terminée : %u réponses, %u sans réponse", c.sonde_reponses, c.sonde_muettes);
    c.messages_reglages.push_back(m);
    return;
  }
  c.sonde_categorie++;
}

// Surveillance d'essai des catégories 03 00 et 03 05 (interrupteur)
inline void surveiller_categories(bool active, uint32_t maintenant) {
  Contexte &c = ctx();
  c.surv_categories = active;
  c.t_surv_categories = maintenant;
  if (active) c.messages_reglages.push_back("Surveillance 03 00 / 03 05 : démarrage");
}
inline bool surv_categories_active(uint32_t maintenant) {
  Contexte &c = ctx();
  if (c.surv_categories && (maintenant - c.t_surv_categories) >= SURV_CATEGORIES_MAX) c.surv_categories = false;
  return c.surv_categories;
}

// Fin d'une écriture : message publié dans le canal des réglages
inline void fin_ecriture(Contexte &c, const std::string &message) {
  c.ecr_etape = ECR_AUCUNE;
  c.ecr_attente = false;
  c.messages_reglages.push_back(message);
}

// Autorisation d'écrire les réglages (interrupteur), valable 60 s : protège
// contre une modification par erreur depuis Home Assistant ou la page web
inline void autoriser_ecriture(bool active, uint32_t maintenant) {
  Contexte &c = ctx();
  c.ecriture_autorisee = active;
  c.t_autorisation = maintenant;
}
inline bool ecriture_autorisee(uint32_t maintenant) {
  Contexte &c = ctx();
  if (c.ecriture_autorisee && (maintenant - c.t_autorisation) >= AUTORISATION_ECRITURE) c.ecriture_autorisee = false;
  return c.ecriture_autorisee;
}

// Demande d'écriture d'un réglage (entité de Home Assistant). Les refus
// immédiats sont publiés dans le canal des réglages ; sinon l'écriture est
// menée par tic() : lecture avant, écriture unique, relecture.
inline void demander_ecriture(uint8_t numero, uint8_t valeur, uint32_t maintenant) {
  Contexte &c = ctx();
  char m[160];
  if (!ecriture_autorisee(maintenant)) {
    snprintf(m, sizeof(m), "Écriture F%u refusée : activer d'abord « Autoriser l'écriture des réglages »", numero);
  } else if (!registre_modifiable(numero)) {
    snprintf(m, sizeof(m), "Écriture F%u refusée : réglage en lecture seule", numero);
  } else if (!valeur_admise(numero, valeur)) {
    snprintf(m, sizeof(m), "Écriture F%u refusée : valeur %u non admise", numero, valeur);
  } else if (c.ecr_etape != ECR_AUCUNE) {
    snprintf(m, sizeof(m), "Écriture F%u refusée : écriture de F%u en cours", numero, c.ecr_registre);
  } else if (c.reglages_actifs) {
    snprintf(m, sizeof(m), "Écriture F%u refusée : lecture des réglages en cours", numero);
  } else {
    c.ecr_etape = ECR_LECTURE_AVANT;
    c.ecr_registre = numero;
    c.ecr_valeur = valeur;
    c.ecr_essais = 0;
    c.ecr_attente = false;
    c.ecr_t_debut = maintenant;
    c.ecr_reponse = -1;
    c.ecr_reponse_brute.clear();
    c.ecr_trame_envoyee = false;
    snprintf(m, sizeof(m), "Écriture F%u %s = %u : demandée", numero, libelle_registre(numero), valeur);
  }
  c.messages_reglages.push_back(m);
}

// Surveillance rapide des cellules (interrupteur piloté par Home Assistant)
inline void surveiller_cellules(bool active, uint32_t maintenant) {
  Contexte &c = ctx();
  c.surveillance = active;
  c.t_debut_surveillance = maintenant;
  c.lectures_sans_reponse = 0;
  c.lecture_suspendue = false;
}
// Vrai si la surveillance est en cours ; l'arrête au-delà de 5 min
inline bool surveillance_active(uint32_t maintenant) {
  Contexte &c = ctx();
  if (c.surveillance && (maintenant - c.t_debut_surveillance) >= SURVEILLANCE_MAX) c.surveillance = false;
  return c.surveillance;
}

// Demande INFORMATION 03 10 (bouton « Interroger la carte »), réponse au journal
inline void demander_information() { ctx().information_demandee = true; }

// Passe au registre suivant ; bilan quand tous sont traités
inline void reglage_suivant() {
  Contexte &c = ctx();
  c.reglage_attente = false;
  c.reglage_essais = 0;
  c.reglage_index++;
  if (c.reglage_index < NB_REGISTRES_ZN7) return;
  c.reglages_actifs = false;
  char m[120];
  snprintf(m, sizeof(m), "Lecture des réglages terminée : %u lus, %u refusés, %u sans réponse",
           c.reglages_lus, c.reglages_refuses, c.reglages_muets);
  c.messages_reglages.push_back(m);
}

// Analyse d'une trame complète reçue de la carte (C2 … C3, encore échappée).
// Retourne un message de commande à publier, ou une chaîne vide.
inline std::string analyser_trame(const std::vector<uint8_t> &octets, uint32_t maintenant) {
  Contexte &c = ctx();
  std::vector<uint8_t> u = desechapper(octets);
  if (!trame_valide(u, c.adresse)) {
    c.trames_invalides++;
    return "";
  }
  // En-tête : C2 60 00 01 adr 13 05 compteur somme | L+1 L charge… | CRC | C3
  const uint8_t compteur = u[7];
  const uint8_t l1 = u[9], l = u[10];
  // Réponse à la dernière requête de came_crp : repère du creux qui suit
  if (c.dernier_compteur_came >= 0 && compteur == (uint8_t) c.dernier_compteur_came) {
    c.t_reponse_came = maintenant;
    c.reponse_came_vue = true;
  }
  // Fin de rafale de came_crp : réponse 03 00 06 (entrées de sécurité)
  if (l1 == 0x07 && l == 0x06 && u.size() >= 18 && u[11] == 0x03 && u[12] == 0x00 && u[13] == 0x06) {
    c.fin_rafale = maintenant;
    c.rafale_vue = true;
    c.cellules = (u[14] & 0x02) ? 1 : 0;   // entrées filaires WW : bit 1 = CX
    if (c.cellules == 1 && c.en_mouvement) c.cellules_coupees_manoeuvre = true;
    c.cellules_neuves = true;
    c.lectures_sans_reponse = 0;
    c.lecture_suspendue = false;
  }
  // Réponse d'état 03 00 01 SS PP
  if (l1 == 0x06 && l == 0x05 && u.size() >= 19 && u[11] == 0x03 && u[12] == 0x00 && u[13] == 0x01) {
    const int ss = u[14];
    const bool mouvement = ss == 0x20 || ss == 0x21 || ss == 0x22;
    // Arrêt en cours de course ou inversion de marche sans commande récente
    // du module : obstacle possible, défaut relu deux fois
    const int avant = c.dernier_etat;
    const bool roulait = avant == 0x20 || avant == 0x21 || avant == 0x22;
    const bool inattendu = roulait && (ss == 0x13 || (mouvement && ss != avant));
    if (inattendu && !commande_explique(c, ss, maintenant)) {
      c.lectures_defaut = 2;
      c.t_lecture_defaut = maintenant;
      // Cellules libres pendant toute la manœuvre : obstacle probable (sinon,
      // réouverture des cellules, déjà signalée par Home Assistant)
      if (!c.cellules_coupees_manoeuvre && c.cellules != 1) {
        const char *quoi = avant == 0x21 ? (ss == 0x20 ? "réouverture pendant la fermeture" : ss == 0x13 ? "arrêt pendant la fermeture" : "inversion pendant la fermeture")
                                         : (ss == 0x21 ? "refermeture pendant l'ouverture" : "arrêt pendant l'ouverture");
        char m[120];
        c.obstacles_probables++;
        if (u[15] <= 100)
          snprintf(m, sizeof(m), "Obstacle probable : %s à %u %% (n°%u)", quoi, u[15], c.obstacles_probables);
        else
          snprintf(m, sizeof(m), "Obstacle probable : %s (n°%u)", quoi, c.obstacles_probables);
        c.obstacle_probable = m;
        c.obstacle_neuf = true;
      }
    }
    if (mouvement && !roulait) c.cellules_coupees_manoeuvre = false;   // nouvelle manœuvre
    if (mouvement && !c.en_mouvement) {
      c.t_debut_mouvement = maintenant;
      c.rang_lecture_manoeuvre = 0;   // première lecture du module : les cellules
    }
    c.en_mouvement = mouvement;
    c.dernier_etat = ss;
    c.derniere_position = u[15];
    c.t_dernier_etat = maintenant;
    c.etat_neuf = true;
    c.lectures_sans_reponse = 0;
    c.lecture_suspendue = false;
    // Commande confirmée par le mouvement, accusé reçu ou non
    if ((c.etat == ATTENTE_MOUVEMENT || c.etat == ATTENTE_ACCUSE) && mouvement_confirme(c, ss)) {
      c.etat = LIBRE;
      return c.nom + " : acceptée, mouvement confirmé";
    }
  }
  // Défaut en cours : 03 00 03 EE (réponse aux requêtes de came_crp ou du module)
  if (l1 == 0x05 && l == 0x04 && u.size() >= 18 && u[11] == 0x03 && u[12] == 0x00 && u[13] == 0x03) {
    if (u[14] != c.defaut) {
      c.defaut = u[14];
      c.defaut_neuf = true;
    }
  }
  // Réponse à une lecture de réglage du module : même compteur, charge « 20 … »
  if (c.reglage_attente && compteur == c.reglage_compteur && u[11] == 0x20) {
    const RegistreZN7 &r = REGISTRES_ZN7[c.reglage_index];
    char m[160];
    if (u[12] == 0x00 && l >= 9 && u.size() >= 23) {
      // 20 00 | 00 RR | 1B 01 | MIN MAX VAL
      snprintf(m, sizeof(m), "F%u %s = %u (plage %u à %u)", r.numero, r.libelle, u[19], u[17], u[18]);
      c.reglages_lus++;
      c.valeurs_lues.push_back({r.numero, u[19]});
    } else {
      snprintf(m, sizeof(m), "F%u %s : refusé (%02X)", r.numero, r.libelle, u[12]);
      c.reglages_refuses++;
    }
    c.messages_reglages.push_back(m);
    reglage_suivant();
    return "";
  }
  // Catégories 03 00 et 03 05 : changement de valeur publié (surveillance d'essai)
  if (l >= 3 && u[11] == 0x03 && u[12] == 0x00 && (u[13] == 0x00 || u[13] == 0x05)) {
    std::string v;
    char o[8];
    for (size_t i = 14; i + 3 < u.size() && i < 11 + (size_t) l; i++) {
      snprintf(o, sizeof(o), v.empty() ? "%02X" : " %02X", u[i]);
      v += o;
    }
    std::string &avant = u[13] == 0x00 ? c.valeur_03_00 : c.valeur_03_05;
    if (v != avant) {
      if (c.surv_categories) {
        snprintf(o, sizeof(o), "%02X", u[13]);
        c.messages_reglages.push_back(std::string("03 ") + o + " : " + (avant.empty() ? "?" : avant) + " -> " + v);
      }
      avant = v;
    }
  }
  // Réponse à une lecture de la sonde (même compteur) : charge complète
  if (c.sonde_attente && compteur == c.sonde_compteur) {
    std::string m;
    char o[8];
    snprintf(o, sizeof(o), "%02X", c.sonde_categorie);
    m = std::string("Sonde 03 ") + o + " :";
    for (size_t i = 11; i + 3 < u.size() && i < 11 + (size_t) l; i++) {
      snprintf(o, sizeof(o), " %02X", u[i]);
      m += o;
    }
    c.sonde_reponses++;
    c.messages_reglages.push_back(m);
    sonde_suivante(c);
    return "";
  }
  // Réponse à une trame de l'écriture d'un réglage (même compteur)
  if (c.ecr_attente && compteur == c.ecr_compteur) {
    c.ecr_attente = false;
    const uint8_t n = c.ecr_registre;
    char m[200];
    if (c.ecr_etape == ECR_ECRITURE) {
      // Format de la réponse à une écriture jamais observé sur ZN7 : charge
      // conservée pour le journal ; la relecture décide dans tous les cas
      char hex[64] = "";
      size_t pos = 0;
      for (size_t i = 11; i + 3 < u.size() && i < 11 + (size_t) l && pos + 4 < sizeof(hex); i++)
        pos += snprintf(hex + pos, sizeof(hex) - pos, i == 11 ? "%02X" : " %02X", u[i]);
      c.ecr_reponse_brute = hex;
      c.ecr_reponse = (u[11] == 0x21 && l >= 2) ? u[12] : 0x100;
      c.ecr_etape = ECR_RELECTURE;
      c.ecr_essais = 0;
      return "";
    }
    // Lecture avant écriture ou relecture : 20 ST | 00 RR | 1B 01 | MIN MAX VAL
    const bool lu = u[11] == 0x20 && u[12] == 0x00 && l >= 9 && u.size() >= 23 && u[14] == n;
    if (!lu) {
      snprintf(m, sizeof(m), "Écriture F%u abandonnée : %s refusée par la carte (%02X %02X)", n,
               c.ecr_etape == ECR_LECTURE_AVANT ? "lecture avant écriture" : "relecture", u[11], u[12]);
      fin_ecriture(c, m);
      return "";
    }
    const uint8_t mini = u[17], maxi = u[18], valeur = u[19];
    // Valeur lue : table des réglages et entité de Home Assistant à jour
    snprintf(m, sizeof(m), "F%u %s = %u (plage %u à %u)", n, libelle_registre(n), valeur, mini, maxi);
    c.messages_reglages.push_back(m);
    c.valeurs_lues.push_back({n, valeur});
    if (c.ecr_etape == ECR_LECTURE_AVANT) {
      if (c.ecr_valeur < mini || c.ecr_valeur > maxi) {
        snprintf(m, sizeof(m), "Écriture F%u refusée : %u hors de la plage %u à %u de la carte", n, c.ecr_valeur, mini, maxi);
        fin_ecriture(c, m);
      } else if (valeur == c.ecr_valeur) {
        snprintf(m, sizeof(m), "Écriture F%u inutile : la carte a déjà %u", n, valeur);
        fin_ecriture(c, m);
      } else {
        c.ecr_etape = ECR_ECRITURE;
        c.ecr_essais = 0;
        c.ecr_t_lecture = maintenant;   // l'écriture attend une réponse d'état plus récente
      }
      return "";
    }
    // Relecture : seule preuve de l'écriture
    std::string reponse = c.ecr_reponse < 0 ? "sans réponse" : ("réponse " + c.ecr_reponse_brute);
    if (valeur == c.ecr_valeur)
      snprintf(m, sizeof(m), "Écriture F%u = %u validée par relecture (%s)", n, valeur, reponse.c_str());
    else
      snprintf(m, sizeof(m), "Écriture F%u non appliquée : %u relu au lieu de %u (%s)", n, valeur, c.ecr_valeur, reponse.c_str());
    fin_ecriture(c, m);
    return "";
  }
  // Accusé de réception d'un des essais de la commande en cours
  if (c.etat == ATTENTE_ACCUSE && l1 == 0x03 && l == 0x02 && u[11] == c.commande[0]) {
    bool notre = false;
    for (uint8_t i = 0; i < c.essais && i < ESSAIS_MAX; i++)
      if (compteur == c.compteurs_essais[i]) notre = true;
    if (notre) {
      if (u[12] == 0x00) {
        c.etat = ATTENTE_MOUVEMENT;
        c.t_accuse = maintenant;
        return "";
      }
      c.etat = LIBRE;
      char code[8];
      snprintf(code, sizeof(code), "%02X", u[12]);
      return c.nom + " : refusée par la carte (code " + code + ")";
    }
  }
  return "";
}

// À appeler pour chaque octet émis ou reçu (rappel octet par octet de l'UART).
// Retourne un message de commande à publier, ou une chaîne vide.
inline std::string sur_octet(bool reception, uint8_t o, uint32_t maintenant) {
  Contexte &c = ctx();
  if (!reception) {
    if (o == 0xC2) {
      c.tampon_tx.assign(1, o);
      c.dans_trame_tx = true;
      c.trame_tx_module = c.trame_module_attendue;
      c.trame_module_attendue = false;
      if (!c.trame_tx_module) {
        // Trame de came_crp : début de rafale après un silence, présence établie
        if ((maintenant - c.dernier_tx) >= SILENCE_DEBUT_RAFALE &&
            (maintenant - c.dernier_rx) >= SILENCE_DEBUT_RAFALE) {
          c.debut_rafale = maintenant;
          c.debut_rafale_vu = true;
        }
        c.t_derniere_trame_came = maintenant;
        c.came_vu = true;
        c.sans_abonne = false;   // came_crp écrit : il est abonné
        c.rang_module = 0;
      }
    } else if (c.dans_trame_tx) {
      c.tampon_tx.push_back(o);
      if (o == 0xC3) {
        c.dans_trame_tx = false;
        if (!c.trame_tx_module) {
          std::vector<uint8_t> u = desechapper(c.tampon_tx);
          if (u.size() >= 8 && u[1] == 0xE0) c.dernier_compteur_came = u[7];
        }
      } else if (c.tampon_tx.size() > 80) {
        c.dans_trame_tx = false;
      }
    }
    c.dernier_tx = maintenant;
    return "";
  }
  c.dernier_rx = maintenant;
  if (o == 0xC2) {
    c.tampon_rx.assign(1, o);
    c.dans_trame = true;
  } else if (c.dans_trame) {
    c.tampon_rx.push_back(o);
    if (o == 0xC3) {
      c.dans_trame = false;
      return analyser_trame(c.tampon_rx, maintenant);
    }
    if (c.tampon_rx.size() > 80) c.dans_trame = false;  // trame anormalement longue
  }
  return "";
}

// Compatibilité (bancs d'essai) : un paquet entier, même horodatage pour tous
// ses octets. Retourne le dernier message de commande produit.
inline std::string sur_paquet(bool reception, const std::vector<uint8_t> &octets, uint32_t maintenant) {
  std::string message;
  for (uint8_t o : octets) {
    std::string m = sur_octet(reception, o, maintenant);
    if (!m.empty()) message = m;
  }
  return message;
}

// Lecture de secours : vrai si le firmware doit lire lui-même l'UART, parce que
// des octets y attendent depuis trop longtemps (aucun abonné à serial_proxy)
inline bool lecture_secours(uint32_t maintenant, size_t disponibles) {
  Contexte &c = ctx();
  if (disponibles == 0) {
    c.octets_en_attente = false;
    return false;
  }
  if (!c.octets_en_attente) {
    c.octets_en_attente = true;
    c.t_octets_en_attente = maintenant;
  }
  const uint32_t seuil = c.sans_abonne ? SECOURS_ETABLI : SECOURS_PREMIER;
  if ((maintenant - c.t_octets_en_attente) < seuil) return false;
  c.sans_abonne = true;
  c.octets_en_attente = false;
  return true;
}

inline bool came_actif(const Contexte &c, uint32_t maintenant) {
  return c.came_vu && (maintenant - c.t_derniere_trame_came) < CAME_INACTIF;
}

// Vrai si la rafale suivante de came_crp est attendue dans « marge » ms
inline bool rafale_proche(const Contexte &c, uint32_t maintenant, uint32_t marge) {
  if (!c.debut_rafale_vu) return false;
  const uint32_t depuis = maintenant - c.debut_rafale;
  return depuis > PERIODE_CAME - marge && depuis < PERIODE_CAME + 500;
}

// Vrai si une trame du module peut partir maintenant sans croiser came_crp
inline bool creux_disponible(const Contexte &c, uint32_t maintenant) {
  if ((maintenant - c.dernier_tx) < 50 || (maintenant - c.dernier_rx) < 30) return false;
  if (!came_actif(c, maintenant))
    return (maintenant - c.dernier_tx) >= SILENCE_SANS_CAME && (maintenant - c.dernier_rx) >= SILENCE_SANS_CAME;
  if (rafale_proche(c, maintenant, MARGE_AVANT_RAFALE)) return false;
  // came_crp attend encore la réponse à sa dernière requête : pas de creux
  if (!c.reponse_came_vue || (int32_t) (c.t_reponse_came - c.t_derniere_trame_came) <= 0) return false;
  // Fenêtre après cette réponse, bornée par la rafale suivante attendue
  const uint32_t depuis = maintenant - c.t_reponse_came;
  int32_t limite = (int32_t) FENETRE_APRES_RAFALE;
  if (c.debut_rafale_vu) {
    const int32_t duree_cycle = (int32_t) (c.t_reponse_came - c.debut_rafale);
    const int32_t avant_rafale = (int32_t) PERIODE_CAME - duree_cycle - (int32_t) MARGE_AVANT_RAFALE;
    if (avant_rafale < limite) limite = avant_rafale;
  }
  return depuis >= DELAI_APRES_RAFALE_MIN && (int32_t) depuis <= limite;
}

// Lecture accélérée active : portail en mouvement (90 s au plus), ou commande
// récente ; suspendue après 3 lectures sans réponse d'état
inline bool lecture_active(const Contexte &c, uint32_t maintenant) {
  if (c.lecture_suspendue) return false;
  const bool mouvement = c.en_mouvement && (maintenant - c.t_debut_mouvement) < MOUVEMENT_MAX;
  const bool commande_recente = c.commande_emise && (maintenant - c.t_commande) < LECTURE_APRES_COMMANDE;
  return mouvement || commande_recente;
}

// Prépare l'émission d'une trame du module (compteur, horodatage, type)
inline uint8_t preparer_trame(Contexte &c, uint32_t maintenant, uint8_t type) {
  c.t_dernier_envoi = maintenant;
  c.deja_envoye = true;
  c.trame_module_attendue = true;
  c.derniere_trame_type = type;
  c.derniere_trame_lecture = type != 0;
  return compteur_module(c);
}

// À appeler régulièrement (toutes les 10 ms). Remplit « a_envoyer » avec la
// trame à écrire sur l'UART, et retourne un message de commande (ou vide).
inline std::string tic(uint32_t maintenant, uint8_t adresse, std::vector<uint8_t> &a_envoyer) {
  Contexte &c = ctx();
  c.adresse = adresse;
  a_envoyer.clear();
  // État périmé : plus de réponse d'état depuis 10 s
  if (c.dernier_etat >= 0 && (maintenant - c.t_dernier_etat) > ETAT_PERIME) {
    c.dernier_etat = -1;
    c.derniere_position = -1;
    c.en_mouvement = false;
    c.etat_neuf = true;
  }
  const bool espacement_ok = !c.deja_envoye || (maintenant - c.t_dernier_envoi) >= ESPACEMENT_MIN;
  switch (c.etat) {
    case ATTENTE_FENETRE: {
      // Nouvel essai d'une même commande : seulement après une nouvelle rafale
      if (c.essais > 0 && came_actif(c, maintenant) && c.debut_rafale == c.rafale_essai &&
          (maintenant - c.t_attente) < ATTENTE_FENETRE_MAX)
        return "";
      if (!espacement_ok) return "";
      bool possible = creux_disponible(c, maintenant);
      // Arrêt prioritaire : 100 ms de silence et aucune rafale attendue sous 150 ms
      if (!possible && est_arret(c))
        possible = (maintenant - c.dernier_tx) >= 100 && (maintenant - c.dernier_rx) >= 100 &&
                   !rafale_proche(c, maintenant, ARRET_MARGE_RAFALE);
      // Émission forcée après 5 s, mais jamais sans silence
      if (!possible && (maintenant - c.t_attente) >= ATTENTE_FENETRE_MAX)
        possible = (maintenant - c.dernier_tx) >= 100 && (maintenant - c.dernier_rx) >= 100;
      if (!possible) return "";
      c.compteur_attendu = preparer_trame(c, maintenant, 0);
      if (c.essais < ESSAIS_MAX) c.compteurs_essais[c.essais] = c.compteur_attendu;
      if (c.longueur == 1)
        a_envoyer = trame_crp(adresse, c.compteur_attendu, {c.commande[0]});
      else
        a_envoyer = trame_crp(adresse, c.compteur_attendu, {c.commande[0], c.commande[1]});
      c.essais++;
      c.t_envoi = maintenant;
      c.rafale_essai = c.debut_rafale;
      c.t_commande = maintenant;
      c.commande_emise = true;
      c.lecture_suspendue = false;
      c.lectures_sans_reponse = 0;
      c.etat = ATTENTE_ACCUSE;
      return "";
    }
    case ATTENTE_ACCUSE:
      if ((maintenant - c.t_envoi) < DELAI_ACCUSE) return "";
      if (c.essais < ESSAIS_MAX) {
        c.etat = ATTENTE_FENETRE;  // nouvel essai au creux suivant
        c.t_attente = maintenant;
        return "";
      }
      c.etat = LIBRE;
      return c.nom + " : sans réponse de la carte après 3 essais";
    case ATTENTE_MOUVEMENT:
      if ((maintenant - c.t_accuse) >= DELAI_MOUVEMENT) {
        c.etat = LIBRE;
        return c.nom + " : acceptée, aucun mouvement constaté";
      }
      break;  // lecture accélérée possible pendant l'attente du mouvement
    default:
      break;
  }
  if (!espacement_ok) return "";
  const bool immobile = !lecture_active(c, maintenant) && c.etat == LIBRE;
  // Lecture du défaut après un arrêt ou une inversion inattendus (portail
  // immobile ou non), sans commande en cours
  if (c.lectures_defaut > 0 && c.etat == LIBRE && (int32_t) (maintenant - c.t_lecture_defaut) >= 0) {
    if (!creux_disponible(c, maintenant)) return "";
    a_envoyer = trame_crp(adresse, preparer_trame(c, maintenant, 6), {0x03, 0x03});
    c.lectures_defaut--;
    c.t_lecture_defaut = maintenant + ECART_LECTURES_DEFAUT;
    return "";
  }
  // Écriture d'un réglage : portail à l'arrêt (état connu, ouvert, fermé,
  // partiel ou arrêté), sans commande en cours, dans un creux de came_crp
  if (c.ecr_etape != ECR_AUCUNE) {
    char m[160];
    if ((maintenant - c.ecr_t_debut) >= ECRITURE_MAX) {
      if (c.ecr_trame_envoyee)
        snprintf(m, sizeof(m), "Écriture F%u : relecture impossible en 60 s, résultat inconnu, relire les réglages", c.ecr_registre);
      else
        snprintf(m, sizeof(m), "Écriture F%u abandonnée après 60 s (portail en mouvement ou carte muette), rien n'a été écrit",
                 c.ecr_registre);
      fin_ecriture(c, m);
      return "";
    }
    const bool arrete = c.dernier_etat == 0x10 || c.dernier_etat == 0x11 || c.dernier_etat == 0x12 || c.dernier_etat == 0x13;
    // Avant l'écriture : état du portail lu après la lecture avant écriture
    // (came_crp le lit toutes les 2 s, le module toutes les 5 s sans lui)
    const bool etat_recent = c.ecr_etape != ECR_ECRITURE || (int32_t) (c.t_dernier_etat - c.ecr_t_lecture) > 0;
    if (immobile && arrete && !c.en_mouvement && etat_recent) {
      if (c.ecr_attente) {
        if ((maintenant - c.ecr_t_envoi) < DELAI_REPONSE_REGISTRE) return "";
        c.ecr_attente = false;
        if (c.ecr_etape == ECR_ECRITURE) {
          // Écriture sans réponse : jamais répétée, relecture quand même
          c.ecr_etape = ECR_RELECTURE;
          c.ecr_essais = 0;
        } else if (c.ecr_essais >= 2) {
          if (c.ecr_etape == ECR_LECTURE_AVANT)
            snprintf(m, sizeof(m), "Écriture F%u abandonnée : lecture avant écriture sans réponse, rien n'a été écrit", c.ecr_registre);
          else
            snprintf(m, sizeof(m), "Écriture F%u : relecture sans réponse, résultat inconnu, relire les réglages", c.ecr_registre);
          fin_ecriture(c, m);
          return "";
        }
      }
      if (!creux_disponible(c, maintenant)) return "";
      c.ecr_compteur = preparer_trame(c, maintenant, c.ecr_etape == ECR_ECRITURE ? 4 : 5);
      if (c.ecr_etape == ECR_ECRITURE) {
        a_envoyer = trame_crp(adresse, c.ecr_compteur, {0x21, 0x00, c.ecr_registre, c.ecr_valeur});
        c.ecr_trame_envoyee = true;
      }
      else {
        a_envoyer = trame_crp(adresse, c.ecr_compteur, {0x20, 0x00, c.ecr_registre});
      }
      c.ecr_essais++;
      c.ecr_attente = true;
      c.ecr_t_envoi = maintenant;
      return "";
    }
  }
  // Lecture des réglages : portail immobile, sans commande en cours
  if (c.reglages_actifs && immobile) {
    if (c.reglage_attente) {
      if ((maintenant - c.reglage_t_envoi) < DELAI_REPONSE_REGISTRE) return "";
      c.reglage_attente = false;
      if (c.reglage_essais >= 2) {
        const RegistreZN7 &r = REGISTRES_ZN7[c.reglage_index];
        char m[120];
        snprintf(m, sizeof(m), "F%u %s : sans réponse", r.numero, r.libelle);
        c.reglages_muets++;
        c.messages_reglages.push_back(m);
        reglage_suivant();
        return "";
      }
    }
    if (!creux_disponible(c, maintenant)) return "";
    c.reglage_compteur = preparer_trame(c, maintenant, 2);
    a_envoyer = trame_crp(adresse, c.reglage_compteur, {0x20, 0x00, REGISTRES_ZN7[c.reglage_index].numero});
    c.reglage_essais++;
    c.reglage_attente = true;
    c.reglage_t_envoi = maintenant;
    return "";
  }
  // Sonde des catégories d'état : portail immobile, sans commande en cours
  if (c.sonde_active && immobile) {
    if (c.sonde_attente) {
      if ((maintenant - c.sonde_t_envoi) < DELAI_REPONSE_REGISTRE) return "";
      c.sonde_attente = false;
      if (c.sonde_essais >= 2) {
        char m[60];
        snprintf(m, sizeof(m), "Sonde 03 %02X : sans réponse", c.sonde_categorie);
        c.sonde_muettes++;
        c.messages_reglages.push_back(m);
        sonde_suivante(c);
        return "";
      }
    }
    if (!creux_disponible(c, maintenant)) return "";
    c.sonde_compteur = preparer_trame(c, maintenant, 7);
    a_envoyer = trame_crp(adresse, c.sonde_compteur, {0x03, c.sonde_categorie});
    c.sonde_essais++;
    c.sonde_attente = true;
    c.sonde_t_envoi = maintenant;
    return "";
  }
  // Demande INFORMATION ponctuelle
  if (c.information_demandee && immobile) {
    if (!creux_disponible(c, maintenant)) return "";
    c.information_demandee = false;
    a_envoyer = trame_crp(adresse, preparer_trame(c, maintenant, 3), {0x03, 0x10});
    return "";
  }
  // Lecture d'entretien sans came_crp (état et cellules toutes les 5 s)
  if (!came_actif(c, maintenant) && !lecture_active(c, maintenant) && c.etat == LIBRE &&
      (maintenant - c.t_entretien) >= ENTRETIEN_SANS_CAME) {
    if (!creux_disponible(c, maintenant)) return "";
    c.t_entretien = maintenant;
    const uint8_t categorie = c.entretien_etat ? 0x01 : 0x06;
    c.entretien_etat = !c.entretien_etat;
    a_envoyer = trame_crp(adresse, preparer_trame(c, maintenant, 1), {0x03, categorie});
    c.lectures++;
    return "";
  }
  // Surveillance d'essai des catégories 03 00 / 03 05, au repos
  const bool surv_cat = surv_categories_active(maintenant) && c.etat == LIBRE;
  if (surv_cat && !lecture_active(c, maintenant) && !surveillance_active(maintenant) &&
      (maintenant - c.t_derniere_surv) >= SURV_CATEGORIES_PERIODE) {
    if (!creux_disponible(c, maintenant)) return "";
    c.t_derniere_surv = maintenant;
    const uint8_t cat = (c.rang_surv++ % 2) ? 0x00 : 0x05;
    a_envoyer = trame_crp(adresse, preparer_trame(c, maintenant, 8), {0x03, cat});
    return "";
  }
  // Lecture accélérée de l'état, et surveillance rapide des cellules
  const bool accelere = lecture_active(c, maintenant);
  const bool surveille = surveillance_active(maintenant) && !c.lecture_suspendue && c.etat == LIBRE;
  if (!accelere && !surveille) return "";
  if (c.lectures_sans_reponse >= LECTURES_SANS_REPONSE_MAX) {
    c.lecture_suspendue = true;   // reprise à la prochaine réponse d'état ou de sécurités
    return "";
  }
  if (!creux_disponible(c, maintenant)) return "";
  // Surveillance demandée : hors manœuvre, cellules seules ; en manœuvre,
  // alternance état / cellules. Sans surveillance, en manœuvre et sans
  // commande en attente : une lecture des cellules sur trois, dont la première
  uint8_t categorie = 0x01;
  if (surveille && (!accelere || c.alterner_cellules)) categorie = 0x06;
  if (surveille && accelere) c.alterner_cellules = !c.alterner_cellules;
  if (!surveille && c.en_mouvement && c.etat == LIBRE) {
    if (c.rang_lecture_manoeuvre % CELLULES_UNE_SUR == 0) categorie = 0x06;
    c.rang_lecture_manoeuvre++;
  }
  // Surveillance d'essai en manœuvre : une lecture sur deux pour 03 05 / 03 00
  if (surv_cat && accelere && (c.rang_surv++ % 2)) {
    const uint8_t cat = ((c.rang_surv / 2) % 2) ? 0x00 : 0x05;
    a_envoyer = trame_crp(adresse, preparer_trame(c, maintenant, 8), {0x03, cat});
    return "";
  }
  a_envoyer = trame_crp(adresse, preparer_trame(c, maintenant, 1), {0x03, categorie});
  c.lectures++;
  c.lectures_sans_reponse++;
  return "";
}

// Position en % pour l'affichage : 10 ouvert = 100, 11 fermé = 0, sinon PP
// (0 à 100) ; -1 si inconnue.
inline int position_pourcent(const Contexte &c) {
  if (c.dernier_etat == 0x10) return 100;
  if (c.dernier_etat == 0x11) return 0;
  if (c.dernier_etat >= 0 && c.derniere_position >= 0 && c.derniere_position <= 100) return c.derniere_position;
  return -1;
}

// Libellé de l'état, mêmes textes que le capteur modèle « Portail état » de HA
inline const char *libelle_etat(int ss) {
  switch (ss) {
    case 0x10: return "Ouvert";
    case 0x11: return "Fermé";
    case 0x12: return "Ouverture partielle";
    case 0x13: return "Arrêté";
    case 0x20: return "Ouverture en cours";
    case 0x21: return "Fermeture en cours";
    case 0x22: return "Ouverture piéton en cours";
    default: return "Inconnu";
  }
}

}  // namespace cmd_crp
