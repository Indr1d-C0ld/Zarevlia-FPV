// Registro di volo stile "blackbox": telemetria a frequenza configurabile, esportazione CSV.
#pragma once
#include <string>
#include <vector>
#include "mfm/drone.hpp"

namespace mfm {

class Blackbox {
public:
    explicit Blackbox(int decimation = 1) : decimation_(decimation) {}
    void record(const DroneTelemetry& t);
    bool writeCsv(const std::string& path) const;
    size_t size() const { return rows_.size(); }
    const std::vector<DroneTelemetry>& rows() const { return rows_; }

private:
    int decimation_;
    long counter_ = 0;
    std::vector<DroneTelemetry> rows_;
};

}  // namespace mfm
