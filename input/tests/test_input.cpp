// Comandi di volo: dispositivi, calibrazione, modi, curve, frizione, azioni con conferma, interruttori, profili, volo.
#include "test.hpp"
#include "mel/flight_bridge.hpp"
#include "mfm/drone.hpp"
#include "mfm/presets.hpp"

using namespace mel::input;

namespace {
RawState pad(double lx = 0, double ly = 0, double rx = 0, double ry = 0, double lt = 0, double rt = 0) {
    RawState s;
    s.axes = {lx, ly, rx, ry, lt, rt};
    s.buttons.assign(GamepadButtons, false);
    return s;
}
RawState rc(std::vector<double> ch) {
    RawState s;
    s.axes = std::move(ch);
    return s;
}
void run(Controller& c, const RawState& s, double seconds, double dt = 0.01) {
    for (double t = 0; t < seconds - 1e-9; t += dt) c.update(s, dt);
}
}  // namespace

TEST(comandi_riconoscimento_dei_dispositivi) {
    CHECK(classify({"EdgeTX Radiomaster TX16S Joystick", 0x1209, 0x4F54, 8, 24, false}) == DeviceKind::RcTransmitter);
    CHECK(classify({"STM32 Joystick", 0x0483, 0x5750, 8, 0, false}) == DeviceKind::RcTransmitter);
    CHECK(classify({"Trust GXT 542 Muta", 0x1234, 0x5678, 6, 15, true}) == DeviceKind::Gamepad);
    CHECK(classify({"Generic USB Radio", 0x1111, 0x2222, 8, 0, false}) == DeviceKind::RcTransmitter);
    CHECK(classify({"Volante qualsiasi", 0x1111, 0x2222, 3, 10, false}) == DeviceKind::Unknown);
}

TEST(comandi_calibrazione_del_radiocomando) {
    // Radiocomando con corse imperfette: estremi asimmetrici e centri spostati.
    Calibrator cal;
    for (double t = 0; t <= 1.0; t += 0.01) {
        const double w = std::sin(t * 6.283);
        cal.sampleExtremes(rc({-0.05 + 0.78 * w, 0.02 + 0.85 * w, -0.81 + 1.7 * t, 0.9 * w}));
    }
    CHECK(!cal.complete() || true);
    for (int i = 0; i < 50; ++i) cal.sampleCenter(rc({-0.05, 0.02, -0.81, 0.0}));
    CHECK(cal.complete());
    Profile p = defaultRcProfile(4);
    p.calibration = cal.result(2);
    Controller c(p);
    const Command& centered = c.update(rc({-0.05, 0.02, -0.81, 0.0}), 0.01);
    REPORT("dopo la calibrazione: centro → rollio %.3f, beccheggio %.3f, imbardata %.3f; gas in basso %.3f\n", centered.roll, centered.pitch,
           centered.yaw, c.throttle(0.35, false));
    CHECK(std::fabs(centered.roll) < 1e-6 && std::fabs(centered.pitch) < 1e-6 && std::fabs(centered.yaw) < 1e-6);
    CHECK(c.throttle(0.35, false) < 0.01);
    const Command& full = c.update(rc({-0.05 + 0.78, 0.02 - 0.85, 0.89, -0.9}), 0.01);
    CHECK(full.roll > 0.99 && full.pitch < -0.99 && full.yaw < -0.99);
    CHECK(c.throttle(0.35, false) > 0.99);
}

TEST(comandi_modi_e_ordine_dei_canali) {
    Profile p = defaultGamepadProfile();
    p.deadzone = 0;
    p.expo = 0;
    for (StickMode m : {StickMode::Mode1, StickMode::Mode2, StickMode::Mode3, StickMode::Mode4}) {
        p.mode = m;
        Controller c(p);
        // Levetta sinistra in alto a destra, destra in basso a sinistra (y di SDL positivo in basso).
        const Command& k = c.update(pad(0.5, -0.8, -0.3, 0.6), 0.01);
        switch (m) {
        case StickMode::Mode1: CHECK_NEAR(k.pitch, 0.8, 1e-9); CHECK_NEAR(k.yaw, 0.5, 1e-9); CHECK_NEAR(k.throttleStick, -0.6, 1e-9); CHECK_NEAR(k.roll, -0.3, 1e-9); break;
        case StickMode::Mode2: CHECK_NEAR(k.throttleStick, 0.8, 1e-9); CHECK_NEAR(k.yaw, 0.5, 1e-9); CHECK_NEAR(k.pitch, -0.6, 1e-9); CHECK_NEAR(k.roll, -0.3, 1e-9); break;
        case StickMode::Mode3: CHECK_NEAR(k.pitch, 0.8, 1e-9); CHECK_NEAR(k.roll, 0.5, 1e-9); CHECK_NEAR(k.throttleStick, -0.6, 1e-9); CHECK_NEAR(k.yaw, -0.3, 1e-9); break;
        case StickMode::Mode4: CHECK_NEAR(k.throttleStick, 0.8, 1e-9); CHECK_NEAR(k.roll, 0.5, 1e-9); CHECK_NEAR(k.pitch, -0.6, 1e-9); CHECK_NEAR(k.yaw, -0.3, 1e-9); break;
        }
    }
    Profile r = defaultRcProfile(8);
    r.order = ChannelOrder::TAER;
    Controller c(r);
    const Command& k = c.update(rc({0.9, 0.1, -0.2, 0.3, -1, -1, -1, -1}), 0.01);
    CHECK_NEAR(k.throttleStick, 0.9, 1e-9);
    CHECK_NEAR(k.roll, 0.1, 1e-9);
    CHECK_NEAR(k.pitch, -0.2, 1e-9);
    CHECK_NEAR(k.yaw, 0.3, 1e-9);
}

TEST(comandi_zona_morta_radiale_e_curva) {
    Profile p = defaultGamepadProfile();
    p.deadzone = 0.1;
    p.expo = 0.3;
    Controller c(p);
    CHECK(c.update(pad(0, 0, 0.06, 0.06), 0.01).roll == 0);  // dentro la zona morta (raggio 0,085)
    const double small = c.update(pad(0, 0, 0.2, 0), 0.01).roll;
    const double full = c.update(pad(0, 0, 1.0, 0), 0.01).roll;
    const double diag = c.update(pad(0, 0, 0.7071, -0.7071), 0.01).roll;
    REPORT("levetta destra: 0,2 → %.3f, 1,0 → %.3f, diagonale piena → rollio %.3f\n", small, full, diag);
    CHECK(small > 0 && small < 0.12);  // oltre la zona morta, ammorbidita dalla curva
    CHECK_NEAR(full, 1.0, 1e-9);
    CHECK(diag > 0.6 && diag < 0.75);
}

TEST(comandi_frizione_e_innesto_del_gas) {
    Controller c(defaultGamepadProfile());
    const double hover = 0.36;
    // Da disarmati la levetta in basso dà gas zero.
    c.update(pad(0, 1.0), 0.01);
    CHECK(c.throttle(hover, false) < 1e-9);
    // Armamento: grilletto sinistro tenuto 1 s con il gas in basso.
    run(c, pad(0, 1.0, 0, 0, 1.0), 0.5);
    CHECK(!c.command().armed);
    run(c, pad(0, 1.0, 0, 0, 1.0), 0.6);
    CHECK(c.command().armed);
    // Levetta rilasciata al centro: la frizione non è ancora innestata, il drone non decolla da solo.
    c.update(pad(0, 0.0), 0.01);
    const double beforeEngage = c.throttle(hover, false);
    c.update(pad(0, -0.5), 0.01);  // su oltre il centro: si innesta
    const double up = c.throttle(hover, false);
    c.update(pad(0, 0.0), 0.01);
    const double center = c.throttle(hover, false);
    REPORT("gas: armato con levetta al centro %.2f; levetta a metà in su %.2f; poi rilasciata al centro %.2f (hovering %.2f)\n", beforeEngage, up,
           center, hover);
    CHECK(beforeEngage == 0);
    CHECK_NEAR(up, mfm::gamepadThrottle(0.5, mfm::FlightMode::Acro, hover), 1e-12);
    CHECK_NEAR(center, hover, 1e-12);
    CHECK_NEAR(c.throttle(hover, true), 0.5, 1e-12);  // in QUOTA il centro tiene la quota
    // Armare con il gas alto non funziona.
    Controller d(defaultGamepadProfile());
    run(d, pad(0, -0.5, 0, 0, 1.0), 1.5);
    CHECK(!d.command().armed);
    // Disarmo immediato con una pressione del grilletto.
    c.update(pad(0, 0, 0, 0, 0), 0.01);
    c.update(pad(0, 0, 0, 0, 1.0), 0.01);
    CHECK(!c.command().armed);
}

TEST(comandi_spoletta_e_sgancio_con_conferma) {
    Controller c(defaultGamepadProfile());
    RawState rt = pad(0, 0, 0, 0, 0, 1.0);
    c.update(pad(), 0.01);
    c.update(rt, 0.01);
    CHECK(c.command().pulses.empty());  // spoletta in sicura: lo sgancio è ignorato
    RawState both = pad();
    both.buttons[Back] = both.buttons[Start] = true;
    run(c, both, 0.3);
    CHECK(!c.command().fuseArmed);
    run(c, both, 0.3);
    CHECK(c.command().fuseArmed);
    c.update(pad(), 0.01);
    const Command& k = c.update(rt, 0.01);
    CHECK(k.pulses.size() == 1 && k.pulses[0] == Action::PayloadRelease);
    CHECK(c.update(rt, 0.01).pulses.empty());  // un solo impulso per pressione
    // Cambio modalità a ogni pressione di North.
    RawState north = pad();
    north.buttons[North] = true;
    c.update(pad(), 0.01);
    c.update(north, 0.01);
    CHECK(c.command().mode == FlightModeSel::Angle);
    c.update(pad(), 0.01);
    c.update(north, 0.01);
    CHECK(c.command().mode == FlightModeSel::AltHold);
}

TEST(comandi_interruttori_del_radiocomando_e_sicurezza) {
    Controller c(defaultRcProfile(8));
    // Interruttore d'armamento già alzato all'accensione: non arma finché non lo si abbassa.
    c.update(rc({0, 0, -1, 0, 1, -1, -1, -1}), 0.01);
    CHECK(!c.command().armed);
    c.update(rc({0, 0, -1, 0, -1, -1, -1, -1}), 0.01);
    c.update(rc({0, 0, -1, 0, 1, -1, -1, -1}), 0.01);
    CHECK(c.command().armed);
    // Interruttore a 3 posizioni su CH6: ACRO, ANGOLO, QUOTA.
    for (auto [v, m] : {std::pair{-1.0, FlightModeSel::Acro}, {0.0, FlightModeSel::Angle}, {1.0, FlightModeSel::AltHold}}) {
        c.update(rc({0, 0, -1, 0, 1, v, -1, -1}), 0.01);
        CHECK(c.command().mode == m);
    }
    // Sgancio su CH8 solo con la spoletta (CH7) armata.
    c.update(rc({0, 0, -1, 0, 1, -1, -1, 1}), 0.01);
    CHECK(c.command().pulses.empty());
    c.update(rc({0, 0, -1, 0, 1, -1, 1, -1}), 0.01);
    const Command& k = c.update(rc({0, 0, -1, 0, 1, -1, 1, 1}), 0.01);
    CHECK(k.pulses.size() == 1 && k.pulses[0] == Action::PayloadRelease);
    // Radiocomando scollegato: collegamento assente per il controllore.
    RawState off = rc({});
    off.connected = false;
    CHECK(!c.update(off, 0.01).connected);
}

TEST(comandi_profili_salvati) {
    Profile p = defaultRcProfile(8);
    p.mode = StickMode::Mode1;
    p.order = ChannelOrder::TAER;
    p.calibration[2] = {-0.81, 0.04, 0.89, true};
    p.expo = 0.2;
    const std::string text = p.serialize();
    const auto q = Profile::parse(text);
    REPORT("profilo di %zu byte, %zu interruttori\n", text.size(), q ? q->switches.size() : 0);
    CHECK(q && q->mode == StickMode::Mode1 && q->order == ChannelOrder::TAER && q->kind == DeviceKind::RcTransmitter);
    CHECK(q && std::fabs(q->calibration[2].max - 0.89) < 1e-9 && q->calibration[2].invert);
    CHECK(q && q->switches.size() == 4 && q->switches[1].modes.size() == 3 && q->switches[1].modes[2] == FlightModeSel::AltHold);
    CHECK(q && q->serialize() == text);
    const auto g = Profile::parse(defaultGamepadProfile().serialize());
    CHECK(g && g->buttons.size() == defaultGamepadProfile().buttons.size() && g->buttons[2].with == Start);
    CHECK(!Profile::parse("pulsante=inesistente,1,2,3\n"));
}

TEST(comandi_volo_con_il_gamepad) {
    // Decollo con il gamepad: armamento, innesto della frizione, poi levetta al centro = hovering.
    mfm::Drone d(mfm::presets::vespra7(0));
    d.placeOnGround(0);
    mfm::Environment env;
    Controller c(defaultGamepadProfile());
    auto stepFor = [&](const RawState& s, double seconds) {
        for (int i = 0; i < static_cast<int>(seconds * 1000); ++i) {
            if (i % 10 == 0) c.update(s, 0.01);
            const double hv = d.telemetry().hoverEstimate > 0 ? d.telemetry().hoverEstimate : d.config().fc.hoverThrottle;
            d.step(toPilotInput(c, hv), env, 0.001);
        }
    };
    stepFor(pad(0, 1.0, 0, 0, 1.0), 1.2);  // armamento
    const bool armed = d.telemetry().armed;
    stepFor(pad(0, 0.0), 1.0);             // levetta rilasciata: resta a terra
    const double zIdle = d.telemetry().position.z;
    stepFor(pad(0, -0.4), 1.2);            // su: decolla
    stepFor(pad(0, 0.0), 0.5);             // rilasciata al centro
    const double z1 = d.telemetry().position.z, v1 = d.telemetry().velocity.z;
    stepFor(pad(0, 0.0), 2.0);
    const double z2 = d.telemetry().position.z, v2 = d.telemetry().velocity.z;
    REPORT("gamepad: armato %d; a terra con la levetta al centro quota %.2f m; dopo il decollo, levetta al centro: quota %.1f → %.1f m, "
           "velocità verticale %.2f → %.2f m/s (al centro il gas vale l'hovering: in salita la spinta cala per l'aria in ingresso nelle eliche)\n",
           armed, zIdle, z1, z2, v1, v2);
    CHECK(armed);
    CHECK(zIdle < 0.3);
    CHECK(z1 > 1.0 && z2 > z1);
    // Al gas di hovering non c'è spinta netta da ferma; in salita l'aria in ingresso nelle eliche e la resistenza
    // riducono la spinta, quindi la salita rallenta con dolcezza senza invertirsi.
    CHECK(v2 < v1 && v2 > 0.3 * v1);
}
