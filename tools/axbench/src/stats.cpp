#include "axbench/stats.h"

#include <algorithm>

namespace axbench {

BackendStats summarize_samples(Backend  backend, std::span<const RunSample> samples) {
    if (samples.empty()) {
        return BackendStats{ .backend = backend, .ok = false };
    }

    double min_ms = samples[0].elapsed_ms;
    double sum_ms = 0.0;
    std::vector<double> times;
    times.reserve(samples.size());

    for (size_t i = 0; i < samples.size(); ++i) {
        const double t = samples[i].elapsed_ms;
        if (t < min_ms) {
            min_ms = t;
        }
        sum_ms += t;
        times.push_back(t);
    }

    std::sort(times.begin(), times.end());
    const size_t n = times.size();
    double median_ms = 0.0;
    if (n % 2 == 1) {
        median_ms = times[n / 2];
    } else {
        median_ms = (times[n / 2 - 1] + times[n / 2]) / 2.0;
    }

    return BackendStats{ .backend = backend, .ok = true, .exit_code = samples[0].exit_code };
}

bool check_outputs_match(std::span<const BackendStats> backends) {
    if (backends.empty()) {
        return false;
    }

    if (!backends[0].ok) {
        return false;
    }

    for (size_t i = 0; i < backends.size(); ++i) {
        if (!backends[i].ok) {
            return false;
        }

        if (backends[i].stdout_text != backends[0].stdout_text) {
            return false;
        }
    }

    return true;
}

// FileBenchResult build_file_result(std::string_view file_path, std::span<const BackendStats> backends) {
//     if (backends.empty()) {
//     }
//
//     for (size_t i = 0; i < backends.size(); ++i) {
//         FileBenchResult;
//     }
// }

}  // namespace axbench
