#include "mel/audio.hpp"

#include <algorithm>
#include <cmath>

namespace mel::audio {
namespace {
constexpr double kTwoPi = 6.283185307179586;
constexpr float kRefRpm = 22000.f;  // giri di riferimento per il livello (gas pieno di un 7 pollici)
// Peso delle armoniche dell'albero: per un'elica a N pale dominano N, 2N, 3N (passaggio delle pale); le altre sono
// il residuo delle differenze fra le pale. La prima (frequenza dell'albero) cresce con lo sbilanciamento.
constexpr int kHarmonics = 12;

float lerp(float a, float b, float k) { return a + (b - a) * k; }
}  // namespace

Synth::Synth(double sampleRate) : sr_(sampleRate) {
    for (int i = 0; i < kRotors; ++i) phase_[static_cast<size_t>(i)] = 0.37 * i;  // fasi diverse: niente somma coerente
}

float Synth::noise() {
    rng_ ^= rng_ << 13;
    rng_ ^= rng_ >> 17;
    rng_ ^= rng_ << 5;
    return static_cast<float>(rng_ & 0xFFFFFFu) / 8388608.f - 1.f;
}

int Synth::activeVoices() const {
    int n = 0;
    for (const Voice& v : voices_) n += v.active ? 1 : 0;
    return n;
}

void Synth::start(std::vector<Note> notes, float gain, float decay) {
    Voice* pick = &voices_[0];
    for (Voice& v : voices_) {
        if (!v.active) { pick = &v; break; }
        if (v.index > pick->index) pick = &v;  // tutte occupate: si ruba quella più avanti
    }
    pick->notes = std::move(notes);
    pick->index = 0;
    pick->t = 0;
    pick->phase = 0;
    pick->lp = 0;
    pick->gain = gain;
    pick->decay = decay;
    pick->active = !pick->notes.empty();
}

void Synth::trigger(Cue c, float gain) {
    const float g = std::clamp(gain, 0.f, 2.f);
    switch (c) {
    // I toni dei regolatori li fanno i motori stessi, usati come altoparlanti: note brevi e squadrate.
    case Cue::PowerOn: start({{988, 0.12f, 0.20f}, {0, 0.03f, 0}, {1175, 0.12f, 0.20f}, {0, 0.03f, 0}, {1480, 0.12f, 0.20f}, {0, 0.25f, 0}, {1480, 0.10f, 0.20f}, {0, 0.06f, 0}, {1976, 0.22f, 0.20f}}, g); break;
    case Cue::Arm: start({{1319, 0.09f, 0.22f}, {0, 0.03f, 0}, {1760, 0.09f, 0.22f}, {0, 0.03f, 0}, {2093, 0.16f, 0.22f}}, g); break;
    case Cue::Disarm: start({{1760, 0.10f, 0.20f}, {0, 0.03f, 0}, {1175, 0.18f, 0.20f}}, g); break;
    case Cue::ModeChange: start({{1568, 0.05f, 0.14f}}, g); break;
    case Cue::Failsafe: start({{2400, 0.14f, 0.26f}, {0, 0.10f, 0}, {2400, 0.14f, 0.26f}, {0, 0.10f, 0}, {2400, 0.14f, 0.26f}, {0, 0.10f, 0}, {1800, 0.30f, 0.26f}}, g); break;
    case Cue::LinkBack: start({{1800, 0.07f, 0.16f}, {0, 0.03f, 0}, {2400, 0.10f, 0.16f}}, g); break;
    case Cue::LowBattery: start({{880, 0.16f, 0.22f}, {0, 0.09f, 0}, {880, 0.16f, 0.22f}}, g); break;
    case Cue::VideoLost: start({{-3500, 0.35f, 0.20f}, {440, 0.25f, 0.14f}}, g); break;
    case Cue::TaskOffered: start({{784, 0.10f, 0.13f}, {0, 0.02f, 0}, {1047, 0.16f, 0.13f}}, g); break;
    case Cue::TaskDone: start({{784, 0.09f, 0.15f}, {988, 0.09f, 0.15f}, {1175, 0.09f, 0.15f}, {1568, 0.22f, 0.15f}}, g); break;
    case Cue::Loss: start({{523, 0.18f, 0.17f}, {415, 0.18f, 0.17f}, {311, 0.36f, 0.17f}}, g); break;
    case Cue::Beeper: start({{3000, 0.18f, 0.24f}, {0, 0.12f, 0}, {3000, 0.18f, 0.24f}}, g); break;
    // Colpi: rumore filtrato e una botta grave, con inviluppo che decade.
    case Cue::Release:
        start({{-900, 0.22f, 0.32f}}, g, 14.f);
        start({{70, 0.25f, 0.45f}}, g, 12.f);
        break;
    case Cue::Impact:
        start({{-2200, 0.30f, 0.50f}}, g, 16.f);
        start({{85, 0.30f, 0.55f}}, g, 10.f);
        break;
    case Cue::Crash:
        start({{-3200, 0.90f, 0.75f}}, g, 4.5f);
        start({{55, 0.70f, 0.80f}}, g, 5.f);
        start({{-700, 1.20f, 0.35f}}, g, 3.f);
        break;
    }
}

int Synth::activeBlasts() const {
    int n = 0;
    for (const BlastVoice& b : blasts_) n += b.active ? 1 : 0;
    return n;
}

void Synth::blast(Blast kind, float size, double distanceM) {
    const double d = std::max(1.0, distanceM);
    // Legge dell'inverso della distanza da 25 m in poi, più l'assorbimento dell'aria; gli acuti si perdono per primi:
    // il taglio del passa-basso scende da 12 kHz vicino a poche centinaia di hertz oltre il chilometro.
    const float gain = std::clamp(size, 0.1f, 4.f) * static_cast<float>(std::min(1.0, 25.0 / d) * std::pow(10.0, -0.008 * d / 20.0));
    if (gain < 0.002f) return;
    const double fc = std::clamp(12000.0 * std::exp(-d / 380.0), 160.0, 12000.0);
    const float k = static_cast<float>(1.0 - std::exp(-kTwoPi * fc / sr_));
    auto add = [&](bool echo, double extraDelay, float g, float kk) {
        BlastVoice* pick = &blasts_[0];
        for (BlastVoice& b : blasts_) {
            if (!b.active) { pick = &b; break; }
            if (b.t > pick->t) pick = &b;
        }
        *pick = BlastVoice{};
        pick->kind = kind;
        pick->active = true;
        pick->echo = echo;
        pick->t = -(d / 343.0 + extraDelay);
        pick->gain = g;
        pick->cutoff = kk;
    };
    add(false, 0.0, gain, k);
    // Eco del terreno: una seconda volta, più tardi, più debole e più sorda (non per il crollo, che è già lungo).
    if (kind != Blast::Collapse && d > 40) add(true, 0.28 + 0.0009 * std::min(d, 600.0), gain * 0.28f, k * 0.45f);
}

void Synth::render(float* out, int frames) {
    const float dt = static_cast<float>(1.0 / sr_);
    const float kFast = 1.f - std::exp(-dt / 0.012f);   // giri: 12 ms, come l'inerzia del suono di un'elica
    const float kSlow = 1.f - std::exp(-dt / 0.08f);    // livelli e vento
    const double nyq = 0.45 * sr_;
    for (int n = 0; n < frames; ++n) {
        airSm_ = lerp(airSm_, target_.airspeed, kSlow);
        droneSm_ = lerp(droneSm_, std::clamp(target_.droneGain, 0.f, 1.f), kSlow);
        hissSm_ = lerp(hissSm_, std::clamp(target_.videoHiss, 0.f, 1.f), kSlow);
        motherSm_ = lerp(motherSm_, std::clamp(target_.motherGain, 0.f, 1.f), kSlow);
        motherRpmSm_ = lerp(motherRpmSm_, target_.motherRpm, kSlow);
        leafSm_ = lerp(leafSm_, std::clamp(target_.foliage, 0.f, 1.f), kSlow);
        masterSm_ = lerp(masterSm_, std::clamp(target_.master, 0.f, 2.f), kSlow);
        fireSm_ = lerp(fireSm_, std::clamp(target_.fire, 0.f, 1.f), kSlow);
        engineSm_ = lerp(engineSm_, std::clamp(target_.engines, 0.f, 1.f), kSlow);
        if (target_.engineRpm > 100.f) engineRpmSm_ = lerp(engineRpmSm_, target_.engineRpm, kSlow);
        const int blades = std::clamp(target_.blades, 2, 6);

        // ---- Motori ed eliche.
        float tonal = 0, level2 = 0, strike = 0;
        for (size_t i = 0; i < kRotors; ++i) {
            rpmSm_[i] = lerp(rpmSm_[i], std::max(0.f, target_.rpm[i]), kFast);
            const double shaftHz = rpmSm_[i] / 60.0;
            if (shaftHz < 3.0) continue;
            phase_[i] += kTwoPi * shaftHz / sr_;
            if (phase_[i] > kTwoPi) phase_[i] -= kTwoPi;
            const float x = std::min(1.5f, rpmSm_[i] / kRefRpm);
            const float amp = x * (0.25f + 0.75f * x);   // il suono cresce più in fretta dei giri
            const float imb = std::clamp(target_.imbalance[i], 0.f, 1.f);
            float s = 0;
            for (int k = 1; k <= kHarmonics; ++k) {
                if (k * shaftHz > nyq) break;
                float w;
                if (k % blades == 0) w = 1.f / static_cast<float>(k / blades);       // passaggio delle pale: 1, 1/2, 1/3
                else if (k == 1) w = 0.06f + 0.9f * imb;                              // albero: sbilanciamento
                else w = 0.05f + 0.25f * imb;                                         // pale diverse fra loro
                s += w * static_cast<float>(std::sin(k * phase_[i] + 0.7 * k * static_cast<double>(i)));
            }
            // Sibilo elettrico del motore (14 poli: 7 coppie), debole.
            if (7 * shaftHz < nyq) s += 0.10f * static_cast<float>(std::sin(7.0 * phase_[i]));
            tonal += amp * s;
            level2 += amp * amp;
            if (target_.strike[i]) strike += 0.5f + 0.5f * static_cast<float>(std::sin(blades * phase_[i]));
        }
        // Rumore a larga banda delle eliche: fruscio fra circa 1,5 e 6 kHz, proporzionale alla spinta.
        const float w = noise();
        propLp_ += 0.48f * (w - propLp_);
        propHp_ += 0.16f * (propLp_ - propHp_);
        const float broadband = (propLp_ - propHp_) * std::sqrt(level2) * 0.9f;
        // Elica che tocca: scariche di rumore al ritmo delle pale.
        const float chop = strike > 0 ? noise() * std::min(1.f, strike) * 0.6f : 0.f;
        float drone = (0.16f * tonal + broadband + chop) * droneSm_;

        // ---- Aria: il vento relativo sul telaio e sul microfono, grave e che sale di tono con la velocità.
        const float v = std::min(1.f, airSm_ / 45.f);
        const float cut = 0.012f + 0.10f * v;
        const float w2 = noise();
        windLp_ += cut * (w2 - windLp_);
        windLp2_ += cut * (windLp_ - windLp2_);
        const float wind = windLp2_ * v * v * 4.2f * droneSm_;
        // Chioma: fruscio acuto e irregolare.
        leafLp_ += 0.30f * (noise() - leafLp_);
        const float leaves = (noise() - leafLp_) * leafSm_ * 0.12f * droneSm_;

        // ---- Drone madre: elica bipala lenta e motore, sentiti dal vano o da vicino.
        float mother = 0;
        if (motherSm_ > 0.001f && motherRpmSm_ > 60.f) {
            const double f = motherRpmSm_ / 60.0;
            motherPhase_ += kTwoPi * f / sr_;
            if (motherPhase_ > kTwoPi) motherPhase_ -= kTwoPi;
            const float t = static_cast<float>(std::sin(2 * motherPhase_) + 0.5 * std::sin(4 * motherPhase_) + 0.25 * std::sin(6 * motherPhase_) + 0.15 * std::sin(motherPhase_));
            motherLp_ += 0.05f * (noise() - motherLp_);
            mother = (0.11f * t + 1.2f * motherLp_) * motherSm_;
        }

        // ---- Fruscio del video analogico negli occhiali.
        const float h = noise();
        hissHp_ += 0.25f * (h - hissHp_);
        const float hiss = (h - hissHp_) * hissSm_ * 0.07f;

        // ---- Suoni a evento.
        float cues = 0;
        for (Voice& vo : voices_) {
            if (!vo.active) continue;
            const Note& nt = vo.notes[vo.index];
            float s = 0;
            if (nt.freq > 0) {
                vo.phase += kTwoPi * nt.freq / sr_;
                if (vo.phase > kTwoPi) vo.phase -= kTwoPi;
                const float sn = static_cast<float>(std::sin(vo.phase));
                // Toni: sinusoide con un po' di terza armonica (suono «di motore»); colpi: sinusoide pura.
                s = vo.decay > 0 ? sn : 0.8f * sn + 0.2f * static_cast<float>(std::sin(3 * vo.phase));
            } else if (nt.freq < 0) {
                const float k = std::min(0.9f, static_cast<float>(kTwoPi * -nt.freq / sr_));
                vo.lp += k * (noise() - vo.lp);
                s = vo.lp * 1.6f;
            }
            float env;
            if (vo.decay > 0) env = std::exp(-vo.decay * static_cast<float>(vo.t));
            else {
                const float a = static_cast<float>(vo.t), r = nt.dur - a;   // rampe di 4 ms: niente schiocchi
                env = std::clamp(std::min(a, r) / 0.004f, 0.f, 1.f);
            }
            cues += s * nt.amp * env * vo.gain;
            vo.t += dt;
            if (vo.t >= nt.dur) {
                vo.t = 0;
                vo.phase = 0;
                if (++vo.index >= vo.notes.size()) vo.active = false;
            }
        }

        // ---- Scoppi: ogni voce è la somma di schiocco, corpo, colpo grave e coda, filtrata secondo la distanza.
        float blasts = 0;
        for (BlastVoice& b : blasts_) {
            if (!b.active) continue;
            b.t += dt;
            if (b.t < 0) continue;   // il suono non è ancora arrivato
            const float t = static_cast<float>(b.t);
            float s = 0;
            const float w1 = noise();
            if (b.kind == Blast::Collapse) {
                // Rombo che monta in tre decimi e dura due secondi e mezzo; sopra, i detriti: colpetti radi che si diradano.
                b.lpBody += 0.03f * (w1 - b.lpBody);
                s = b.lpBody * 9.f * (1.f - std::exp(-t / 0.3f)) * std::exp(-t / 1.1f);
                if (noise() > 0.9990f - 0.0006f * std::exp(-t / 0.9f)) b.click = 0.6f + 0.4f * noise();
                b.click *= 0.9975f;
                b.lpTail += 0.25f * (noise() - b.lpTail);
                s += b.lpTail * b.click * std::exp(-t / 1.6f) * 1.4f;
                if (t > 4.5f) b.active = false;
            } else {
                const bool fuel = b.kind == Blast::FuelFire;
                // Schiocco: rumore senza i bassi, dodici millisecondi.
                b.hp += 0.2f * (w1 - b.hp);
                if (!fuel && !b.echo) s += (w1 - b.hp) * std::exp(-t / 0.012f) * 1.1f;
                // Corpo: rumore sotto il chilohertz, due decimi (più lungo e più cupo per la vampata).
                b.lpBody += (fuel ? 0.035f : 0.11f) * (w1 - b.lpBody);
                s += b.lpBody * (fuel ? 5.5f : 3.4f) * std::exp(-t / (fuel ? 0.5f : 0.18f)) * (fuel ? (1.f - std::exp(-t / 0.06f)) : 1.f);
                // Colpo grave: sinusoide che scende da un centinaio di hertz a una quarantina.
                const double f = 38.0 + 70.0 * std::exp(-b.t / 0.05);
                b.phase += kTwoPi * f / sr_;
                s += static_cast<float>(std::sin(b.phase)) * std::exp(-t / 0.22f) * (fuel ? 0.5f : 1.0f);
                // Coda: rombo sotto i 150 Hz che monta subito e si spegne in un paio di secondi.
                b.lpTail += 0.018f * (noise() - b.lpTail);
                s += b.lpTail * 7.f * (1.f - std::exp(-t / 0.05f)) * std::exp(-t / 0.9f);
                if (t > 3.5f) b.active = false;
            }
            // Distanza: due passa-basso in cascata.
            b.lpDist += b.cutoff * (s - b.lpDist);
            b.lpDist2 += b.cutoff * (b.lpDist - b.lpDist2);
            blasts += b.lpDist2 * b.gain;
        }

        // ---- Motori diesel dei mezzi a terra: sei cilindri a quattro tempi, quindi tre scoppi a giro. Il timbro è la
        // frequenza degli scoppi con le armoniche, il mezzo ordine che dà il battito irregolare, e il rumore della
        // combustione che pulsa con gli scoppi.
        float engine = 0;
        if (engineSm_ > 0.001f) {
            enginePhase_ += kTwoPi * (engineRpmSm_ / 60.0) / sr_;
            if (enginePhase_ > 2 * kTwoPi) enginePhase_ -= 2 * kTwoPi;   // due giri: un ciclo completo
            const double p = enginePhase_;
            const float tone = static_cast<float>(0.50 * std::sin(3 * p) + 0.30 * std::sin(6 * p + 0.7) + 0.16 * std::sin(9 * p + 1.9) +
                                                  0.22 * std::sin(1.5 * p + 0.3) + 0.12 * std::sin(0.5 * p) + 0.10 * std::sin(p + 1.1));
            engineLp_ += 0.02f * (noise() - engineLp_);
            engineLp2_ += 0.30f * (noise() - engineLp2_);
            const float pulse = 0.55f + 0.45f * static_cast<float>(std::sin(3 * p));
            engine = (0.16f * tone + 1.1f * engineLp_ * pulse + 0.012f * (engineLp2_ - engineLp_) * pulse * pulse) * engineSm_;
        }

        // ---- Incendio vicino: rombo sordo che respira e crepitio di schiocchi radi.
        float fire = 0;
        if (fireSm_ > 0.001f) {
            fireLp_ += 0.02f * (noise() - fireLp_);
            fireLfo_ += 0.0004f * (noise() - fireLfo_);
            fire = fireLp_ * (2.2f + 60.f * fireLfo_) * fireSm_;
            if (noise() > 1.f - 0.0006f * fireSm_) crackle_ = 0.35f + 0.65f * std::fabs(noise());
            crackle_ *= 0.994f;
            const float c = noise();
            crackleHp_ += 0.3f * (c - crackleHp_);
            fire += (c - crackleHp_) * crackle_ * 0.5f * fireSm_;
        }

        const float gD = std::clamp(target_.droneVolume, 0.f, 1.5f), gA = std::clamp(target_.ambientVolume, 0.f, 1.5f);
        const float gB = std::clamp(target_.blastVolume, 0.f, 1.5f), gC = std::clamp(target_.cueVolume, 0.f, 1.5f);
        const float mix = (drone * gD + (wind + leaves + mother + hiss + fire + engine) * gA + cues * gC + blasts * gB) * masterSm_;
        out[n] = std::tanh(mix);   // limitatore morbido: mai oltre ±1
    }
}

float listenerGain(double distanceM) {
    const double d = std::max(15.0, distanceM);
    const double g = (15.0 / d) * std::pow(10.0, -0.012 * (d - 15.0) / 20.0);   // assorbimento dell'aria: 12 dB/km
    return g < 0.004 ? 0.f : static_cast<float>(g);
}

}  // namespace mel::audio
