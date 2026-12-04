// Audio sintetizzato: silenzio, frequenza delle pale, livelli, limiti, suoni a evento, ascolto realistico.
#include "test.hpp"
#include "mel/audio.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

using namespace mel::audio;

namespace {
std::vector<float> run(Synth& s, double seconds) {
    std::vector<float> b(static_cast<size_t>(seconds * s.sampleRate()));
    s.render(b.data(), static_cast<int>(b.size()));
    return b;
}
double rms(const std::vector<float>& b, size_t from = 0) {
    double a = 0;
    for (size_t i = from; i < b.size(); ++i) a += static_cast<double>(b[i]) * b[i];
    return std::sqrt(a / static_cast<double>(std::max<size_t>(1, b.size() - from)));
}
double peak(const std::vector<float>& b) {
    double p = 0;
    for (float x : b) p = std::max(p, static_cast<double>(std::fabs(x)));
    return p;
}
// Ampiezza della componente a f Hz (Goertzel).
double tone(const std::vector<float>& b, double f, double sr, size_t from) {
    const double w = 2 * 3.141592653589793 * f / sr, c = 2 * std::cos(w);
    double s1 = 0, s2 = 0;
    for (size_t i = from; i < b.size(); ++i) { const double s0 = b[i] + c * s1 - s2; s2 = s1; s1 = s0; }
    return std::sqrt(std::max(0.0, s1 * s1 + s2 * s2 - c * s1 * s2)) * 2.0 / static_cast<double>(b.size() - from);
}
State hover(float rpm) {
    State s;
    s.rpm = {rpm, rpm, rpm, rpm};
    return s;
}
}  // namespace

TEST(audio_silenzio_a_motori_fermi) {
    Synth s;
    s.setState(State{});
    const auto b = run(s, 0.5);
    CHECK(peak(b) < 1e-5);
    CHECK(s.activeVoices() == 0);
}

TEST(audio_frequenza_di_passaggio_delle_pale) {
    // Un solo rotore a 9000 giri con elica tripala: albero a 150 Hz, pale a 450 Hz. Le pale dominano.
    Synth s;
    State st;
    st.rpm = {9000, 0, 0, 0};
    s.setState(st);
    const auto b = run(s, 1.0);
    const size_t from = b.size() / 4;
    const double shaft = tone(b, 150, 48000, from), bpf = tone(b, 450, 48000, from), off = tone(b, 520, 48000, from), bpf2 = tone(b, 900, 48000, from);
    REPORT("un rotore a 9000 giri: albero 150 Hz %.4f, pale 450 Hz %.4f, seconda 900 Hz %.4f, fuori armonica 520 Hz %.4f\n", shaft, bpf, bpf2, off);
    CHECK(bpf > 5 * shaft);
    CHECK(bpf > 20 * off);
    CHECK(bpf2 > 0.3 * bpf && bpf2 < 0.7 * bpf);
    // Elica rovinata: cresce la vibrazione alla frequenza dell'albero.
    Synth d;
    st.imbalance = {0.8f, 0, 0, 0};
    d.setState(st);
    const auto bd = run(d, 1.0);
    CHECK(tone(bd, 150, 48000, from) > 5 * shaft);
}

TEST(audio_il_livello_segue_i_giri) {
    double prev = 0;
    for (float rpm : {4000.f, 9000.f, 15000.f, 22000.f}) {
        Synth s;
        s.setState(hover(rpm));
        const auto b = run(s, 0.6);
        const double r = rms(b, b.size() / 3);
        REPORT("quattro rotori a %5.0f giri: livello efficace %.3f, picco %.3f\n", rpm, r, peak(b));
        CHECK(r > prev * 1.2);
        prev = r;
    }
    CHECK_RANGE(prev, 0.15, 0.75);   // a gas pieno forte ma non schiacciato sul limitatore
}

TEST(audio_mai_oltre_il_limite) {
    Synth s;
    State st = hover(30000);
    st.airspeed = 60;
    st.foliage = 1;
    st.videoHiss = 1;
    st.motherRpm = 6000;
    st.motherGain = 1;
    st.strike = {true, true, true, true};
    st.master = 2;
    s.setState(st);
    for (Cue c : {Cue::Crash, Cue::Impact, Cue::Failsafe, Cue::Arm}) s.trigger(c, 2.f);
    const auto b = run(s, 1.5);
    CHECK(peak(b) <= 1.0);
    bool finite = true;
    for (float x : b) finite = finite && std::isfinite(x);
    CHECK(finite);
}

TEST(audio_vento_con_la_velocita) {
    double prev = -1;
    for (float v : {0.f, 10.f, 25.f, 40.f}) {
        Synth s;
        State st;
        st.airspeed = v;
        s.setState(st);
        const auto b = run(s, 1.0);
        const double r = rms(b, b.size() / 2);
        REPORT("aria a %2.0f m/s: livello %.4f\n", v, r);
        CHECK(r > prev);
        prev = r;
    }
    CHECK_RANGE(prev, 0.03, 0.4);
}

TEST(audio_suoni_a_evento_cominciano_e_finiscono) {
    for (Cue c : {Cue::PowerOn, Cue::Arm, Cue::Disarm, Cue::ModeChange, Cue::Failsafe, Cue::LinkBack, Cue::LowBattery, Cue::VideoLost, Cue::TaskOffered,
                  Cue::TaskDone, Cue::Loss, Cue::Release, Cue::Impact, Cue::Crash, Cue::Beeper}) {
        Synth s;
        s.trigger(c);
        const auto a = run(s, 0.05);
        CHECK(rms(a) > 0.005);
        run(s, 2.5);
        CHECK(s.activeVoices() == 0);
        const auto z = run(s, 0.1);
        CHECK(peak(z) < 1e-5);
    }
    // L'armamento sale di tono: l'ultima nota è a 2093 Hz.
    Synth s;
    s.trigger(Cue::Arm);
    run(s, 0.26);
    const auto last = run(s, 0.12);
    CHECK(tone(last, 2093, 48000, 0) > 10 * tone(last, 1319, 48000, 0));
    // Più suoni insieme, anche oltre le voci disponibili: nessun errore.
    Synth m;
    for (int i = 0; i < 20; ++i) m.trigger(Cue::Impact, 0.5f);
    CHECK(m.activeVoices() <= 8);
    CHECK(peak(run(m, 0.3)) <= 1.0);
}

TEST(audio_ascolto_realistico_con_la_distanza) {
    CHECK_NEAR(listenerGain(0), 1.0, 1e-6);
    CHECK_NEAR(listenerGain(15), 1.0, 1e-6);
    CHECK_RANGE(listenerGain(150), 0.07, 0.11);
    CHECK(listenerGain(300) < listenerGain(150));
    CHECK(listenerGain(3000) == 0.f);
    REPORT("guadagno d'ascolto: 50 m %.3f, 150 m %.3f, 500 m %.3f, 1 km %.4f\n", listenerGain(50), listenerGain(150), listenerGain(500), listenerGain(1000));
    // A drone lontano i motori tacciono, gli avvisi no.
    Synth s;
    State st = hover(12000);
    st.droneGain = 0;
    s.setState(st);
    run(s, 1.0);
    CHECK(peak(run(s, 0.3)) < 1e-3);
    s.trigger(Cue::TaskOffered);
    CHECK(rms(run(s, 0.1)) > 0.01);
}

namespace {
// Energia in una banda: differenza fra due passa-basso a un polo (grezzo ma sufficiente per confrontare).
double band(const std::vector<float>& b, double lo, double hi, double sr = 48000) {
    const double ka = 1 - std::exp(-6.283185307179586 * lo / sr), kb = 1 - std::exp(-6.283185307179586 * hi / sr);
    double a = 0, c = 0, e = 0;
    for (float x : b) { a += ka * (x - a); c += kb * (x - c); e += (c - a) * (c - a); }
    return std::sqrt(e / static_cast<double>(std::max<size_t>(1, b.size())));
}
}  // namespace

TEST(audio_scoppio_ritardo_e_distanza) {
    // A 343 m lo scoppio arriva dopo un secondo: prima silenzio, poi il colpo.
    Synth s;
    s.blast(Blast::Explosion, 1.f, 343.0);
    const auto before = run(s, 0.95);
    const auto after = run(s, 0.6);
    CHECK(peak(before) < 1e-5);
    CHECK(rms(after) > 0.002);
    // Più vicino è più forte; più lontano è più debole e più sordo (meno acuti rispetto ai bassi).
    double prevLevel = 1e9, prevBright = 1e9;
    for (double d : {30.0, 150.0, 600.0, 1500.0}) {
        Synth x;
        x.blast(Blast::Explosion, 1.f, d);
        run(x, d / 343.0);
        const auto b = run(x, 1.0);
        const double level = rms(b), bright = band(b, 1500, 8000) / std::max(1e-9, band(b, 30, 250));
        REPORT("scoppio a %4.0f m: ritardo %.2f s, livello %.4f, acuti/bassi %.3f\n", d, d / 343.0, level, bright);
        CHECK(level < prevLevel);
        CHECK(bright < prevBright);
        prevLevel = level;
        prevBright = bright;
    }
    // Oltre qualche chilometro non si sente più; vicino non supera il limite; alla fine tace.
    Synth far;
    far.blast(Blast::Explosion, 1.f, 9000.0);
    CHECK(far.activeBlasts() == 0);
    Synth near;
    for (int i = 0; i < 14; ++i) near.blast(Blast::Explosion, 4.f, 5.0);
    const auto loud = run(near, 0.5);
    CHECK(peak(loud) <= 1.0);
    run(near, 6.0);
    CHECK(near.activeBlasts() == 0);
    CHECK(peak(run(near, 0.2)) < 1e-4);
}

TEST(audio_motori_dei_mezzi_a_terra) {
    // Il livello segue la vicinanza; il timbro è grave e la nota fondamentale è quella degli scoppi (tre a giro).
    double prev = -1;
    for (float g : {0.f, 0.3f, 1.f}) {
        Synth s;
        State st;
        st.engines = g;
        st.engineRpm = 1400;
        s.setState(st);
        run(s, 0.5);
        const auto x = run(s, 2.0);
        const double r = rms(x);
        REPORT("motori a %.1f: livello %.4f\n", g, r);
        CHECK(r > prev);
        prev = r;
        if (g == 1.f) {
            CHECK(band(x, 40, 110) > 1.5 * band(x, 400, 1100));   // 1400 giri: scoppi a 70 Hz
            CHECK(band(x, 20, 500) > 5 * band(x, 2000, 12000));  // grave
        }
    }
    CHECK_RANGE(prev, 0.02, 0.3);
}

TEST(audio_crollo_vampata_e_incendio) {
    // Il crollo dura più di due secondi ed è grave; la vampata non ha lo schiocco dello scoppio.
    Synth c;
    c.blast(Blast::Collapse, 2.f, 60.0);
    run(c, 60.0 / 343.0);
    const auto c1 = run(c, 1.0), c2 = run(c, 1.2);
    REPORT("crollo: primo secondo %.4f, dopo %.4f\n", rms(c1), rms(c2));
    CHECK(rms(c1) > 0.005 && rms(c2) > 0.2 * rms(c1));
    Synth e, f;
    e.blast(Blast::Explosion, 1.f, 30.0);
    f.blast(Blast::FuelFire, 1.f, 30.0);
    run(e, 30.0 / 343.0);
    run(f, 30.0 / 343.0);
    const auto e1 = run(e, 0.03), f1 = run(f, 0.03);
    CHECK(band(e1, 3000, 12000) > 4 * band(f1, 3000, 12000));
    // Incendio: il livello segue la vicinanza; a zero tace.
    double prev = -1;
    for (float fire : {0.f, 0.3f, 1.f}) {
        Synth s;
        State st;
        st.fire = fire;
        s.setState(st);
        run(s, 0.5);
        const double r = rms(run(s, 2.0));
        REPORT("incendio a %.1f: livello %.4f\n", fire, r);
        CHECK(r > prev);
        prev = r;
    }
    CHECK_RANGE(prev, 0.01, 0.3);
}

TEST(audio_volumi_per_gruppo) {
    // Ogni gruppo ha il suo volume: a zero quel gruppo tace e gli altri restano.
    auto level = [](float drone, float ambient) {
        Synth s;
        State st;
        st.rpm = {9000, 9000, 9000, 9000};
        st.airspeed = 20;
        st.droneVolume = drone;
        st.ambientVolume = ambient;
        s.setState(st);
        run(s, 0.5);
        return rms(run(s, 1.0));
    };
    const double all = level(1, 1), noDrone = level(0, 1), noAmbient = level(1, 0), none = level(0, 0);
    REPORT("livelli: tutto %.4f, senza drone %.4f, senza ambiente %.4f, niente %.5f\n", all, noDrone, noAmbient, none);
    CHECK(noDrone < 0.6 * all && noDrone > 0.001);
    CHECK(noAmbient < all && noAmbient > 0.5 * all);
    CHECK(none < 1e-4);
    // Scoppi: a zero non si sentono.
    Synth a, b;
    State mute;
    mute.blastVolume = 0;
    b.setState(mute);
    a.blast(Blast::Explosion, 1.f, 10.0);
    b.blast(Blast::Explosion, 1.f, 10.0);
    CHECK(rms(run(a, 0.5)) > 0.01 && rms(run(b, 0.5)) < 1e-4);
}
