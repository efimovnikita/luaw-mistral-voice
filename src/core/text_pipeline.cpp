#include "core/text_pipeline.hpp"

#include <cstring>
#include <utility>

namespace luaw {

std::string clean_pocket_rewrites(std::string s) {
    static const std::pair<const char *, const char *> replacements[] = {
        {"Boysee", "Boise"},
        {"Luft-hansa", "Lufthansa"},
        {"Kwantas", "Qantas"},
        {"Volahris", "Volaris"},
        {"Con-tour", "Contour"},
        {"Kah-tar", "Qatar"},
        {"Kuh-reer", "Career"},
        {"Alleejiant", "Allegiant"},
        {"re-routed", "rerouted"},
        {"clozed", "closed"},
        {"un-able", "unable"},
        {"Un-able", "Unable"},
        {"O Hair", "O'Hare"},
        {"Teeter-burrow", "Teterboro"},
        {"Signuhcher", "Signature"},
        {"Pillahtus", "Pilatus"},
        {"Tune air", "Tunair"},
        {"Alja-REE", "Algerie"},
        {"Skip-holl", "Schiphol"},
        {"Albu-kerkee", "Albuquerque"},
    };
    for (const auto &[from, to] : replacements) {
        size_t pos = 0;
        size_t flen = std::strlen(from);
        size_t tlen = std::strlen(to);
        while ((pos = s.find(from, pos)) != std::string::npos) {
            s.replace(pos, flen, to);
            pos += tlen;
        }
    }
    return s;
}

} // namespace luaw
