// Eventi pubblicati dal nucleo del mondo (design/08 §7): servono a statistiche, regia (W4) e stazione di terra.
#pragma once
#include <string>
#include <vector>

namespace mel::world {

struct Event {
    double time = 0;      // s del mondo
    std::string type;     // "meteo.fronte", "stagione", "convoglio.partito", "convoglio.arrivato", "convoglio.perso",
                          // "ponte.riparato", "ponte.stato", "scorta.critica", "civili.mercato", …
    std::string subject;  // località, ponte, convoglio: senza tabulazioni né a capo
    double value = 0;
    std::string text;     // frase leggibile in italiano, senza tabulazioni né a capo
};

// Registro: i moduli vi aggiungono, il mondo lo conserva (ultimi kKeep eventi) e lo salva.
class EventLog {
public:
    static constexpr size_t kKeep = 400;
    void add(Event e) {
        events_.push_back(std::move(e));
        ++total_;
        if (events_.size() > kKeep) events_.erase(events_.begin(), events_.begin() + (events_.size() - kKeep));
    }
    void add(double time, std::string type, std::string subject, double value = 0, std::string text = {}) {
        add(Event{time, std::move(type), std::move(subject), value, std::move(text)});
    }
    const std::vector<Event>& events() const { return events_; }
    size_t total() const { return total_; }   // contatore di tutti gli eventi, anche quelli già scartati
    size_t count(const std::string& type) const {
        size_t n = 0;
        for (auto& e : events_) n += e.type == type;
        return n;
    }
    void clear() { events_.clear(); total_ = 0; }
    void restore(std::vector<Event> ev, size_t total) { events_ = std::move(ev); total_ = total; }

private:
    std::vector<Event> events_;
    size_t total_ = 0;
};

}  // namespace mel::world
