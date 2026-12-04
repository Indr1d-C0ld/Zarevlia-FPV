// Scrive un WAV di prova (mono, 16 bit, 48 kHz) con una sequenza di volo: da ascoltare per giudicare i suoni.
// Uso: melaudio_demo [uscita.wav]
#include "mel/audio.hpp"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <vector>

using namespace mel::audio;

int main(int argc, char** argv) {
    const char* path = argc > 1 ? argv[1] : "melchior_audio.wav";
    Synth s;
    std::vector<float> all;
    State st;
    auto run = [&](double sec) {
        std::vector<float> b(static_cast<size_t>(sec * 48000));
        s.setState(st);
        s.render(b.data(), static_cast<int>(b.size()));
        all.insert(all.end(), b.begin(), b.end());
    };
    // Passi brevi con i giri che cambiano: rampa lineare di giri e velocità.
    auto ramp = [&](double sec, float rpm1, float v1) {
        const float rpm0 = st.rpm[0], v0 = st.airspeed;
        const int n = static_cast<int>(sec / 0.02);
        for (int i = 1; i <= n; ++i) {
            const float k = static_cast<float>(i) / static_cast<float>(n);
            for (size_t m = 0; m < kRotors; ++m) st.rpm[m] = (rpm0 + (rpm1 - rpm0) * k) * (1.f + 0.015f * static_cast<float>(std::sin(0.9 * i + 1.7 * static_cast<double>(m))));
            st.airspeed = v0 + (v1 - v0) * k;
            run(0.02);
        }
        for (size_t m = 0; m < kRotors; ++m) st.rpm[m] = rpm1;
    };
    s.trigger(Cue::PowerOn); run(1.4);
    s.trigger(Cue::Arm); run(0.5);
    ramp(0.4, 2600, 0); run(1.0);            // armato: eliche al minimo
    ramp(0.8, 11000, 0); ramp(1.5, 8800, 2); // decollo, poi hovering
    s.trigger(Cue::ModeChange); run(0.6);
    ramp(1.5, 14000, 28); run(2.0);          // volo veloce
    ramp(0.5, 19000, 34); ramp(1.2, 9500, 12);
    s.trigger(Cue::TaskOffered); run(1.2);
    s.trigger(Cue::LowBattery); run(1.0);
    s.trigger(Cue::Failsafe); run(1.6);
    s.trigger(Cue::LinkBack); run(0.8);
    s.trigger(Cue::TaskDone); run(1.2);
    ramp(2.0, 7600, 1);                      // discesa
    st.strike = {true, false, false, false}; run(0.25); st.strike = {};
    s.trigger(Cue::Impact, 0.8f); ramp(0.3, 2600, 0); run(0.6);
    s.trigger(Cue::Disarm); ramp(0.4, 0, 0); run(1.0);
    s.trigger(Cue::Crash); run(1.6);         // per confronto: lo schianto
    // Scoppi a distanze diverse (si sente il ritardo), la vampata di un serbatoio, un incendio vicino, un crollo.
    st = State{};
    s.blast(Blast::Explosion, 1.f, 20); run(3.0);
    s.blast(Blast::Explosion, 1.f, 150); run(3.5);
    s.blast(Blast::Explosion, 1.f, 600); run(5.0);
    s.blast(Blast::FuelFire, 1.6f, 40); run(1.0);
    st.fire = 0.9f; run(5.0);
    st.fire = 0.25f; run(3.0);
    st.fire = 0; run(0.5);
    s.blast(Blast::Collapse, 2.f, 80); run(5.0);
    // Motori dei mezzi a terra: una colonna che si avvicina, passa sotto e si allontana; poi un mezzo solo, più veloce.
    for (int i = 0; i <= 80; ++i) { const float d = std::fabs(i - 40) * 9.f; st.engines = std::min(1.f, 3.f / (1.f + (d / 30.f) * (d / 30.f))); st.engineRpm = 1280; run(0.15); }
    st.engines = 0; run(0.8);
    for (int i = 0; i <= 40; ++i) { const float d = std::fabs(i - 20) * 14.f; st.engines = 1.f / (1.f + (d / 30.f) * (d / 30.f)); st.engineRpm = 1750; run(0.12); }
    st.engines = 0; run(0.8);

    std::FILE* f = std::fopen(path, "wb");
    if (!f) { std::fprintf(stderr, "non posso scrivere %s\n", path); return 1; }
    const std::uint32_t n = static_cast<std::uint32_t>(all.size()), bytes = n * 2, rate = 48000, byteRate = rate * 2, riff = 36 + bytes, fmtLen = 16;
    const std::uint16_t pcm = 1, ch = 1, align = 2, bits = 16;
    std::fwrite("RIFF", 1, 4, f); std::fwrite(&riff, 4, 1, f); std::fwrite("WAVEfmt ", 1, 8, f); std::fwrite(&fmtLen, 4, 1, f);
    std::fwrite(&pcm, 2, 1, f); std::fwrite(&ch, 2, 1, f); std::fwrite(&rate, 4, 1, f); std::fwrite(&byteRate, 4, 1, f);
    std::fwrite(&align, 2, 1, f); std::fwrite(&bits, 2, 1, f); std::fwrite("data", 1, 4, f); std::fwrite(&bytes, 4, 1, f);
    for (float x : all) { const std::int16_t v = static_cast<std::int16_t>(std::lrint(x * 32000.f)); std::fwrite(&v, 2, 1, f); }
    std::fclose(f);
    std::printf("%s: %.1f s\n", path, static_cast<double>(n) / 48000.0);
    return 0;
}
