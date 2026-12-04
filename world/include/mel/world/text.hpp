// Utilità di testo comuni ai moduli del mondo: lettura dei CSV di world/data e campi separati da tabulazione dei
// salvataggi. Solo intestazione.
#pragma once
#include <cstdio>
#include <fstream>
#include <string>
#include <vector>

namespace mel::world {

inline std::vector<std::string> splitFields(const std::string& line, char sep) {
    std::vector<std::string> f;
    std::string cur;
    for (char c : line) {
        if (c == sep) { f.push_back(cur); cur.clear(); }
        else if (c != '\r') cur += c;
    }
    f.push_back(cur);
    return f;
}

// Righe di un CSV semplice (senza virgolette), intestazione esclusa. Vuoto se il file manca.
inline std::vector<std::vector<std::string>> readCsv(const std::string& path) {
    std::vector<std::vector<std::string>> rows;
    std::ifstream in(path);
    std::string line;
    bool header = true;
    while (std::getline(in, line)) {
        if (header) { header = false; continue; }
        if (line.empty() || line == "\r") continue;
        rows.push_back(splitFields(line, ','));
    }
    return rows;
}

// Numero con tutte le cifre (i salvataggi devono ricaricare lo stato identico).
inline std::string num(double v) {
    char b[40];
    std::snprintf(b, sizeof b, "%.17g", v);
    return b;
}

}  // namespace mel::world
