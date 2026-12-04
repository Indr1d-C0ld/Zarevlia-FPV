#include "mfm/blackbox.hpp"
#include <fstream>

namespace mfm {

void Blackbox::record(const DroneTelemetry& t) {
    if (counter_++ % decimation_ == 0) rows_.push_back(t);
}

bool Blackbox::writeCsv(const std::string& path) const {
    std::ofstream f(path);
    if (!f) return false;
    f << "time,gyro_x,gyro_y,gyro_z,sp_x,sp_y,sp_z,pid_x,pid_y,pid_z";
    const size_t nm = rows_.empty() ? 0 : rows_.front().motorRpm.size();
    for (size_t i = 0; i < nm; ++i) f << ",cmd" << i << ",rpm" << i << ",amp" << i << ",thrust" << i;
    f << ",vbat,ibat,mah,soc,pos_x,pos_y,pos_z,vel_x,vel_y,vel_z,roll,pitch,yaw,tilt,armed,saturated\n";
    for (const auto& r : rows_) {
        f << r.time << ',' << r.gyroDps.x << ',' << r.gyroDps.y << ',' << r.gyroDps.z << ',' << r.setpointDps.x << ','
          << r.setpointDps.y << ',' << r.setpointDps.z << ',' << r.pidSum.x << ',' << r.pidSum.y << ',' << r.pidSum.z;
        for (size_t i = 0; i < nm; ++i)
            f << ',' << r.motorCommand[i] << ',' << r.motorRpm[i] << ',' << r.motorCurrent[i] << ',' << r.thrust[i];
        f << ',' << r.batteryVoltage << ',' << r.batteryCurrent << ',' << r.consumedMah << ',' << r.soc << ','
          << r.position.x << ',' << r.position.y << ',' << r.position.z << ',' << r.velocity.x << ',' << r.velocity.y
          << ',' << r.velocity.z << ',' << r.roll << ',' << r.pitch << ',' << r.yaw << ',' << r.tilt << ','
          << r.armed << ',' << r.saturated << '\n';
    }
    return true;
}

}  // namespace mfm
