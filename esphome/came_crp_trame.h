#pragma once
// Construction des trames CRP émises directement par le module (boutons de test),
// indépendamment de l'intégration came_crp de Home Assistant.
#include <cstdint>
#include <vector>
#include <initializer_list>

// Ancien compteur de trame du module (départ 0x80), plus utilisé par
// l'ordonnanceur : came_crp parcourt aussi 00 à FF, les deux pouvaient
// coïncider (constat I2 de l'audit). Voir cmd_crp::compteur_module.
inline uint8_t &compteur_trame_module() {
  static uint8_t compteur = 0x80;
  return compteur;
}

// Construit une trame CRP complète vers la carte d'adresse « adresse » :
//   C2 | E0 00 13 05 01 adresse compteur somme | L+1 L commande… | CRC16 | C3
// - somme : complément à 256 de la somme des octets d'en-tête ;
// - élément (comme encode_request de came_crp) : longueur de l'élément (L + 1),
//   longueur L de la commande, puis ses L octets ; « 03 02 10 04 » pour 10 04,
//   « 02 01 01 » pour l'arrêt 01 ;
// - CRC-16 polynôme A001, initialisé à 0, octet de poids fort en premier ;
// - échappement : C2 -> DB D2, C3 -> DB D3, DB -> DB DD.
inline std::vector<uint8_t> trame_crp(uint8_t adresse, uint8_t compteur,
                                      std::initializer_list<uint8_t> commande) {
  std::vector<uint8_t> brut = {0xE0, 0x00, 0x13, 0x05, 0x01, adresse, compteur};
  uint8_t somme = 0;
  for (auto o : brut) somme += o;
  brut.push_back((uint8_t) (0x100 - somme));
  brut.push_back((uint8_t) (commande.size() + 1));
  brut.push_back((uint8_t) commande.size());
  for (auto o : commande) brut.push_back(o);
  uint16_t crc = 0;
  for (auto o : brut) {
    crc ^= o;
    for (int i = 0; i < 8; i++) crc = (crc & 1) ? (crc >> 1) ^ 0xA001 : (crc >> 1);
  }
  brut.push_back(crc >> 8);
  brut.push_back(crc & 0xFF);
  std::vector<uint8_t> trame = {0xC2};
  for (auto o : brut) {
    if (o == 0xC2) { trame.push_back(0xDB); trame.push_back(0xD2); }
    else if (o == 0xC3) { trame.push_back(0xDB); trame.push_back(0xD3); }
    else if (o == 0xDB) { trame.push_back(0xDB); trame.push_back(0xDD); }
    else trame.push_back(o);
  }
  trame.push_back(0xC3);
  return trame;
}
