#include "mel/input.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <sstream>

namespace mel::input {

namespace {
constexpr int kTriggerL = GamepadButtons, kTriggerR = GamepadButtons + 1;  // grilletti come pulsanti virtuali

std::string lower(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
const char* kModeNames[] = {"ACRO", "ANGOLO", "ORIZZONTE", "QUOTA", "POSIZIONE"};
const char* kActionNames[] = {"armamento", "tartaruga", "modalita", "spoletta", "sgancio", "telecamera", "profilo_osd",
                              "canale_vtx", "stazione", "cicalino"};
std::optional<Action> actionByName(const std::string& n) {
    for (int i = 0; i < 10; ++i) if (n == kActionNames[i]) return static_cast<Action>(i);
    return std::nullopt;
}
std::optional<FlightModeSel> modeByName(const std::string& n) {
    for (int i = 0; i < 5; ++i) if (n == kModeNames[i]) return static_cast<FlightModeSel>(i);
    return std::nullopt;
}
}  // namespace

const char* actionName(Action a) { return kActionNames[static_cast<int>(a)]; }

// ---------------------------------------------------------------- Dispositivi
DeviceKind classify(const DeviceInfo& d) {
    // Radiocomandi e ricevitori USB noti (firmware aperti in modalità joystick e altri). Gli identificativi USB sono
    // dati pubblici dei produttori.
    static const std::pair<uint16_t, uint16_t> rc[] = {{0x1209, 0x4F54}, {0x4F54, 0x1209}, {0x0483, 0x5750}, {0x0483, 0x5710},
                                                       {0x2CA3, 0x1020}, {0x06F7, 0x0003}, {0x284E, 0x79A1}};
    for (const auto& [v, p] : rc) if (d.vendor == v && d.product == p) return DeviceKind::RcTransmitter;
    if (d.standardGamepad) return DeviceKind::Gamepad;
    const std::string n = lower(d.name);
    for (const char* k : {"edgetx", "opentx", "radio", "transmitter", "joystick rc", "elrs", "crsf"})
        if (n.find(k) != std::string::npos) return DeviceKind::RcTransmitter;
    for (const char* k : {"gamepad", "controller", "trust gxt", "xbox", "x-box"})
        if (n.find(k) != std::string::npos) return DeviceKind::Gamepad;
    return DeviceKind::Unknown;
}

// ---------------------------------------------------------------- Calibrazione
double AxisCalibration::apply(double raw) const {
    double v = raw >= center ? (raw - center) / std::max(1e-6, max - center) : (raw - center) / std::max(1e-6, center - min);
    v = std::clamp(v, -1.0, 1.0);
    return invert ? -v : v;
}

void Calibrator::sampleExtremes(const RawState& s) {
    if (min_.size() < s.axes.size()) { min_.resize(s.axes.size(), 1e9); max_.resize(s.axes.size(), -1e9); }
    for (size_t i = 0; i < s.axes.size(); ++i) { min_[i] = std::min(min_[i], s.axes[i]); max_[i] = std::max(max_[i], s.axes[i]); }
}

void Calibrator::sampleCenter(const RawState& s) {
    if (centerSum_.size() < s.axes.size()) centerSum_.resize(s.axes.size(), 0);
    for (size_t i = 0; i < s.axes.size(); ++i) centerSum_[i] += s.axes[i];
    ++centerSamples_;
}

bool Calibrator::complete(double minTravel) const {
    if (min_.size() < 4) return false;
    for (size_t i = 0; i < 4; ++i) if (max_[i] - min_[i] < minTravel) return false;
    return centerSamples_ > 0;
}

std::vector<AxisCalibration> Calibrator::result(int throttle) const {
    std::vector<AxisCalibration> out(min_.size());
    for (size_t i = 0; i < min_.size(); ++i) {
        AxisCalibration& c = out[i];
        c.min = min_[i];
        c.max = max_[i];
        const bool hasCenter = centerSamples_ > 0 && static_cast<int>(i) != throttle && i < centerSum_.size();
        c.center = hasCenter ? centerSum_[i] / centerSamples_ : 0.5 * (c.min + c.max);
        if (c.max - c.min < 1e-3) { c.min = -1; c.max = 1; c.center = 0; }  // asse fermo: si lascia com'è
    }
    return out;
}

// ---------------------------------------------------------------- Profili
Profile defaultGamepadProfile() {
    Profile p;
    p.device = "TRUST GXT 542 Muta";
    p.kind = DeviceKind::Gamepad;
    p.buttons = {
        {Action::Arm, kTriggerL, -1, 1.0},           // grilletto sinistro tenuto 1 s con il gas in basso; premuto da armati disarma
        {Action::PayloadRelease, kTriggerR, -1, 0},  // grilletto destro: sgancio, solo con la spoletta armata
        {Action::FuseArm, Back, Start, 0.5},         // Back + Start tenuti 0,5 s: arma o mette in sicura la spoletta
        {Action::ModeNext, North, -1, 0},
        {Action::Turtle, West, -1, 0.5},
        {Action::CameraMode, DpadUp, -1, 0},
        {Action::OsdProfile, DpadRight, -1, 0},
        {Action::VtxChannelNext, DpadLeft, -1, 0},
        {Action::Beeper, DpadDown, -1, 0},
        {Action::OpenGcs, Guide, -1, 0},
    };
    return p;
}

Profile defaultRcProfile(int channels) {
    Profile p;
    p.device = "radiocomando";
    p.kind = DeviceKind::RcTransmitter;
    p.deadzone = 0.0;
    p.expo = 0.0;  // le curve le ha già il radiocomando
    p.ratesProfile = "radiocomando";
    p.calibration.assign(static_cast<size_t>(std::max(channels, 4)), AxisCalibration{});
    p.switches = {{Action::Arm, 4, 2, {}},
                  {Action::ModeNext, 5, 3, {FlightModeSel::Acro, FlightModeSel::Angle, FlightModeSel::AltHold}},
                  {Action::FuseArm, 6, 2, {}},
                  {Action::PayloadRelease, 7, 2, {}}};
    return p;
}

std::string Profile::serialize() const {
    std::ostringstream o;
    o << "dispositivo=" << device << "\ntipo=" << (kind == DeviceKind::RcTransmitter ? "radiocomando" : "gamepad")
      << "\nmodo=" << static_cast<int>(mode) << "\nordine=" << static_cast<int>(order) << "\nzona_morta=" << deadzone
      << "\nexpo=" << expo << "\nsoglia_grilletti=" << triggerThreshold << "\nrates=" << ratesProfile << "\n";
    for (size_t i = 0; i < calibration.size(); ++i) {
        const auto& c = calibration[i];
        o << "calibrazione=" << i << "," << c.min << "," << c.center << "," << c.max << "," << (c.invert ? 1 : 0) << "\n";
    }
    for (const auto& b : buttons) o << "pulsante=" << actionName(b.action) << "," << b.button << "," << b.with << "," << b.holdS << "\n";
    for (const auto& s : switches) {
        o << "interruttore=" << actionName(s.action) << "," << s.channel << "," << s.positions;
        for (auto m : s.modes) o << "," << kModeNames[static_cast<int>(m)];
        o << "\n";
    }
    o << "ciclo_modalita=";
    for (size_t i = 0; i < modeCycle.size(); ++i) o << (i ? "," : "") << kModeNames[static_cast<int>(modeCycle[i])];
    o << "\n";
    return o.str();
}

std::optional<Profile> Profile::parse(const std::string& text) {
    Profile p;
    p.buttons.clear();
    p.switches.clear();
    p.modeCycle.clear();
    std::istringstream in(text);
    std::string line;
    auto split = [](const std::string& s) {
        std::vector<std::string> v;
        std::stringstream ss(s);
        std::string x;
        while (std::getline(ss, x, ',')) v.push_back(x);
        return v;
    };
    try {
        while (std::getline(in, line)) {
            const size_t eq = line.find('=');
            if (eq == std::string::npos) continue;
            const std::string k = line.substr(0, eq), v = line.substr(eq + 1);
            if (k == "dispositivo") p.device = v;
            else if (k == "tipo") p.kind = v == "radiocomando" ? DeviceKind::RcTransmitter : DeviceKind::Gamepad;
            else if (k == "modo") p.mode = static_cast<StickMode>(std::stoi(v));
            else if (k == "ordine") p.order = static_cast<ChannelOrder>(std::stoi(v));
            else if (k == "zona_morta") p.deadzone = std::stod(v);
            else if (k == "expo") p.expo = std::stod(v);
            else if (k == "soglia_grilletti") p.triggerThreshold = std::stod(v);
            else if (k == "rates") p.ratesProfile = v;
            else if (k == "calibrazione") {
                const auto f = split(v);
                const size_t i = std::stoul(f.at(0));
                if (p.calibration.size() <= i) p.calibration.resize(i + 1);
                p.calibration[i] = {std::stod(f.at(1)), std::stod(f.at(2)), std::stod(f.at(3)), f.at(4) == "1"};
            } else if (k == "pulsante") {
                const auto f = split(v);
                const auto a = actionByName(f.at(0));
                if (!a) return std::nullopt;
                p.buttons.push_back({*a, std::stoi(f.at(1)), std::stoi(f.at(2)), std::stod(f.at(3))});
            } else if (k == "interruttore") {
                const auto f = split(v);
                const auto a = actionByName(f.at(0));
                if (!a) return std::nullopt;
                SwitchBinding s{*a, std::stoi(f.at(1)), std::stoi(f.at(2)), {}};
                for (size_t i = 3; i < f.size(); ++i) if (auto m = modeByName(f[i])) s.modes.push_back(*m);
                p.switches.push_back(s);
            } else if (k == "ciclo_modalita") {
                for (const auto& x : split(v)) if (auto m = modeByName(x)) p.modeCycle.push_back(*m);
            }
        }
    } catch (...) {
        return std::nullopt;
    }
    if (p.modeCycle.empty()) p.modeCycle = {FlightModeSel::Acro};
    return p;
}

// ---------------------------------------------------------------- Comandi
Controller::Controller(Profile p) : p_(std::move(p)) {
    cmd_.kind = p_.kind == DeviceKind::RcTransmitter ? "radiocomando" : "gamepad";
    cmd_.mode = p_.modeCycle.empty() ? FlightModeSel::Acro : p_.modeCycle.front();
    armBlocked_ = p_.kind == DeviceKind::RcTransmitter;  // armamento solo dopo aver visto l'interruttore spento
}

double Controller::stickCurve(double v) const {
    const double e = std::clamp(p_.expo, 0.0, 1.0);
    return v * (1.0 - e) + e * v * v * v;
}

void Controller::gamepadSticks(const RawState& s) {
    auto ax = [&](int i) { return i < static_cast<int>(s.axes.size()) ? s.axes[static_cast<size_t>(i)] : 0.0; };
    // Zona morta radiale per ciascuna levetta, poi curva. Y verso l'alto positivo.
    auto stick = [&](double x, double y, double& ox, double& oy) {
        const double r = std::hypot(x, y);
        if (r < p_.deadzone) { ox = oy = 0; return; }
        const double k = std::min(1.0, (r - p_.deadzone) / (1.0 - p_.deadzone)) / r;
        ox = stickCurve(std::clamp(x * k, -1.0, 1.0));
        oy = stickCurve(std::clamp(y * k, -1.0, 1.0));
    };
    double lx, ly, rx, ry;
    stick(ax(LeftX), -ax(LeftY), lx, ly);
    // Il gas non passa per la zona morta della levetta (la frizione ha bisogno di tutta la corsa vicino al centro).
    const double lyRaw = std::clamp(-ax(LeftY), -1.0, 1.0), ryRaw = std::clamp(-ax(RightY), -1.0, 1.0);
    stick(ax(RightX), -ax(RightY), rx, ry);
    switch (p_.mode) {
    case StickMode::Mode1: cmd_.pitch = ly; cmd_.yaw = lx; cmd_.throttleStick = ryRaw; cmd_.roll = rx; break;
    case StickMode::Mode2: cmd_.throttleStick = lyRaw; cmd_.yaw = lx; cmd_.pitch = ry; cmd_.roll = rx; break;
    case StickMode::Mode3: cmd_.pitch = ly; cmd_.roll = lx; cmd_.throttleStick = ryRaw; cmd_.yaw = rx; break;
    case StickMode::Mode4: cmd_.throttleStick = lyRaw; cmd_.roll = lx; cmd_.pitch = ry; cmd_.yaw = rx; break;
    }
    cmd_.absoluteThrottle = false;
}

void Controller::rcSticks(const RawState& s) {
    auto ch = [&](int i) {
        if (i >= static_cast<int>(s.axes.size())) return 0.0;
        const double raw = s.axes[static_cast<size_t>(i)];
        return i < static_cast<int>(p_.calibration.size()) ? p_.calibration[static_cast<size_t>(i)].apply(raw) : std::clamp(raw, -1.0, 1.0);
    };
    int a = 0, e = 1, t = 2, r = 3;
    switch (p_.order) {
    case ChannelOrder::AETR: break;
    case ChannelOrder::TAER: t = 0; a = 1; e = 2; r = 3; break;
    case ChannelOrder::AERT: a = 0; e = 1; r = 2; t = 3; break;
    case ChannelOrder::RETA: r = 0; e = 1; t = 2; a = 3; break;
    }
    cmd_.roll = stickCurve(ch(a));
    cmd_.pitch = stickCurve(ch(e));
    cmd_.yaw = stickCurve(ch(r));
    cmd_.throttleStick = ch(t);
    cmd_.absoluteThrottle = true;
}

const Command& Controller::update(const RawState& s, double dt) {
    cmd_.pulses.clear();
    cmd_.connected = s.connected;
    if (!s.connected) {  // dispositivo perso: il controllore di volo vede il collegamento assente (failsafe)
        wasConnected_ = false;
        held_.clear();
        return cmd_;
    }
    wasConnected_ = true;
    const bool rc = p_.kind == DeviceKind::RcTransmitter;
    if (rc) rcSticks(s); else gamepadSticks(s);

    if (rc) {
        auto ch = [&](int i) {
            if (i < 0 || i >= static_cast<int>(s.axes.size())) return -1.0;
            const double raw = s.axes[static_cast<size_t>(i)];
            return i < static_cast<int>(p_.calibration.size()) ? p_.calibration[static_cast<size_t>(i)].apply(raw) : raw;
        };
        for (const auto& sw : p_.switches) {
            const double v = ch(sw.channel);
            const int pos = sw.positions >= 3 ? (v < -1.0 / 3 ? 0 : v > 1.0 / 3 ? 2 : 1) : (v > 0 ? 1 : 0);
            const auto last = lastSwitchPos_.find(sw.channel);
            const bool changedUp = last != lastSwitchPos_.end() && pos > last->second;
            lastSwitchPos_[sw.channel] = pos;
            switch (sw.action) {
            case Action::Arm:
                if (pos == 0) armBlocked_ = false;  // l'interruttore va visto spento almeno una volta
                cmd_.armed = !armBlocked_ && pos == 1;
                break;
            case Action::Turtle: cmd_.turtle = pos == 1; break;
            case Action::FuseArm: cmd_.fuseArmed = pos == 1; break;
            case Action::ModeNext:
                if (!sw.modes.empty()) cmd_.mode = sw.modes[std::min(static_cast<size_t>(pos), sw.modes.size() - 1)];
                break;
            case Action::PayloadRelease:
                if (changedUp && cmd_.fuseArmed) cmd_.pulses.push_back(Action::PayloadRelease);
                break;
            default:
                if (changedUp) cmd_.pulses.push_back(sw.action);
                break;
            }
        }
    } else {
        std::vector<bool> b(static_cast<size_t>(GamepadButtons + 2), false);
        for (size_t i = 0; i < s.buttons.size() && i < static_cast<size_t>(GamepadButtons); ++i) b[i] = s.buttons[i];
        auto ax = [&](int i) { return i < static_cast<int>(s.axes.size()) ? s.axes[static_cast<size_t>(i)] : 0.0; };
        b[kTriggerL] = ax(TriggerLeft) > p_.triggerThreshold;
        b[kTriggerR] = ax(TriggerRight) > p_.triggerThreshold;
        if (lastButtons_.size() != b.size()) lastButtons_.assign(b.size(), false);
        for (size_t k = 0; k < p_.buttons.size(); ++k) {
            const ButtonBinding& bb = p_.buttons[k];
            const bool down = bb.button >= 0 && b[static_cast<size_t>(bb.button)] && (bb.with < 0 || b[static_cast<size_t>(bb.with)]);
            const bool pressed = down && !(lastButtons_[static_cast<size_t>(bb.button)] && (bb.with < 0 || lastButtons_[static_cast<size_t>(bb.with)]));
            double& h = held_[static_cast<int>(k)];
            const double before = h;
            h = down ? h + dt : 0.0;
            const bool holdFired = bb.holdS > 0 && before < bb.holdS && h >= bb.holdS;
            const bool fire = bb.holdS > 0 ? holdFired : pressed;
            switch (bb.action) {
            case Action::Arm:
                // Si arma appena le due condizioni sono vere insieme: pressione tenuta per il tempo richiesto e gas in
                // basso (soglia larga: le levette dei pad economici non arrivano a fondo corsa). Una pressione arma
                // una volta sola; da armati, una nuova pressione disarma subito.
                armHold_ = bb.holdS > 0 ? std::min(1.0, h / bb.holdS) : (down ? 1.0 : 0.0);
                if (!down) armLatch_ = false;
                if (cmd_.armed && pressed) { cmd_.armed = false; clutchEngaged_ = false; armLatch_ = true; }
                else if (!cmd_.armed && down && !armLatch_ && h >= bb.holdS && cmd_.throttleStick <= -0.8) { cmd_.armed = true; armLatch_ = true; }
                break;
            case Action::FuseArm: if (fire) cmd_.fuseArmed = !cmd_.fuseArmed; break;
            case Action::Turtle: if (fire && !cmd_.armed) cmd_.turtle = !cmd_.turtle; break;
            case Action::ModeNext:
                if (fire && !p_.modeCycle.empty()) {
                    const auto it = std::find(p_.modeCycle.begin(), p_.modeCycle.end(), cmd_.mode);
                    const size_t i = it == p_.modeCycle.end() ? 0 : static_cast<size_t>(it - p_.modeCycle.begin()) + 1;
                    cmd_.mode = p_.modeCycle[i % p_.modeCycle.size()];
                }
                break;
            case Action::PayloadRelease: if (fire && cmd_.fuseArmed) cmd_.pulses.push_back(Action::PayloadRelease); break;
            default: if (fire) cmd_.pulses.push_back(bb.action); break;
            }
        }
        lastButtons_ = b;
    }
    if (!cmd_.armed) clutchEngaged_ = false;
    return cmd_;
}

double Controller::throttle(double hover, bool altitudeMode) {
    const double st = std::clamp(cmd_.throttleStick, -1.0, 1.0);
    if (cmd_.absoluteThrottle) return 0.5 * (st + 1.0);
    if (!cmd_.armed) return 0.5 * (st + 1.0);  // da disarmati: levetta in basso = 0 (per armare)
    // Innesto della frizione: dopo l'armamento il gas resta al minimo finché la levetta non passa sopra il centro.
    if (!clutchEngaged_) {
        if (st > 0.2) clutchEngaged_ = true;
        else return 0.0;
    }
    if (altitudeMode) return 0.5 + 0.5 * st;  // velocità verticale nulla al centro
    return st >= 0 ? hover + st * (1.0 - hover) : hover + st * hover;
}

}  // namespace mel::input
