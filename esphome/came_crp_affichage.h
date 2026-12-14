// Mise en forme lisible des valeurs affichées par la passerelle du portail.
// Inclus dans le firmware par « esphome: includes: » (came-crp.yaml).
#pragma once

#include <cstdint>
#include <string>

#include "esphome/core/helpers.h"

// Durée lisible : les deux plus grandes unités utiles parmi mois (30 j), j, h,
// min et s. Exemples : « 42 s », « 3 min 12 s », « 2 h 5 min », « 4 j 3 h ».
inline std::string duree_lisible(uint64_t secondes) {
  static const char *const noms[] = {"mois", "j", "h", "min", "s"};
  static const uint32_t durees[] = {2592000, 86400, 3600, 60, 1};
  std::string texte;
  int debut = -1;
  for (int i = 0; i < 5; i++) {
    const uint32_t q = secondes / durees[i];
    secondes -= (uint64_t) q * durees[i];
    if (debut < 0 && q > 0)
      debut = i;
    // Unité principale et unité suivante seulement, si non nulles
    if (debut >= 0 && i <= debut + 1 && q > 0) {
      if (!texte.empty())
        texte += " ";
      texte += esphome::str_sprintf("%u %s", (unsigned) q, noms[i]);
    }
  }
  return texte.empty() ? std::string("0 s") : texte;
}

// Taille lisible en base 1024, virgule décimale à la française :
// « 512 o », « 42,9 Ko », « 1,3 Mo ». Une décimale sous 100, aucune au-delà.
// Calcul en entiers pour éviter les flottants.
inline std::string taille_lisible(uint64_t octets) {
  static const char *const unites[] = {"o", "Ko", "Mo", "Go"};
  if (octets < 1024)
    return esphome::str_sprintf("%u o", (unsigned) octets);
  uint64_t diviseur = 1;
  int i = 0;
  while (i < 3 && octets >= diviseur * 1024) {
    diviseur *= 1024;
    i++;
  }
  // Valeur en dixièmes d'unité, arrondie ; si l'arrondi atteint 1024,
  // passage à l'unité supérieure (« 1,0 Mo » plutôt que « 1024 Ko »)
  uint64_t dixiemes = (octets * 10 + diviseur / 2) / diviseur;
  if (dixiemes >= 10240 && i < 3) {
    diviseur *= 1024;
    i++;
    dixiemes = (octets * 10 + diviseur / 2) / diviseur;
  }
  if (dixiemes < 1000)
    return esphome::str_sprintf("%u,%u %s", (unsigned) (dixiemes / 10), (unsigned) (dixiemes % 10), unites[i]);
  return esphome::str_sprintf("%u %s", (unsigned) ((dixiemes + 5) / 10), unites[i]);
}

// Taille totale du tas de l'ESP8266 : du symbole _heap_start (fin des données
// statiques, défini par l'éditeur de liens) à 0x3FFFC000, bornes utilisées par
// umm_malloc (umm_malloc_cfgport.h du framework). 0 sur une autre puce.
#ifdef USE_ESP8266
extern "C" char _heap_start[];
inline uint32_t tas_total() { return 0x3FFFC000UL - (uint32_t) &_heap_start[0]; }
#else
inline uint32_t tas_total() { return 0; }
#endif

// Mémoire lisible : « 23,1 Ko libres / 45,4 Ko » (total inconnu : libre seul)
inline std::string memoire_lisible(uint64_t libre, uint64_t total) {
  if (total == 0) return taille_lisible(libre) + " libres";
  return taille_lisible(libre) + " libres / " + taille_lisible(total);
}

// Signal Wi-Fi lisible : éventail de 4 barres, qualité et niveau, par exemple
// « ▂▄▆▁ 70 % bon (-65 dBm) ». Qualité = 2 × (dBm + 100), bornée à 0-100 %
// (convention usuelle) ; barres : 1 à partir de -90 dBm, puis -80, -70, -60.
inline std::string signal_lisible(float dbm) {
  static const char *const pleines[] = {"\u2582", "\u2584", "\u2586", "\u2588"};
  static const char *const vide = "\u2581";
  static const int seuils[] = {-90, -80, -70, -60};
  std::string barres;
  for (int i = 0; i < 4; i++) barres += dbm >= seuils[i] ? pleines[i] : vide;
  int qualite = (int) (2 * (dbm + 100));
  if (qualite < 0) qualite = 0;
  if (qualite > 100) qualite = 100;
  const char *avis = dbm >= -60 ? "excellent" : dbm >= -70 ? "bon" : dbm >= -80 ? "moyen" : dbm >= -90 ? "faible" : "très faible";
  return barres + esphome::str_sprintf(" %d %% %s (%d dBm)", qualite, avis, (int) dbm);
}
