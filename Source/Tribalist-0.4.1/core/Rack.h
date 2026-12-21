// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "Engine.h"

namespace emx {
class Rack {
public:
    Rack();
    ~Rack();
    void reset(int rate) noexcept; // retain all bindings
    void clearBank() noexcept; // quiescent, before reclaiming the previous bank
    bool bind(int id, SampleView) noexcept; // immutable checked mono PCM, one bind per slot
    bool listen(int id) noexcept; // 0 releases
    void cut(int part) noexcept;
    // On synth onset (including legato), hit simply ends any previous throw.
    // On drums source is the active ID, not necessarily Sound::source.
    void hit(int part, int source, double gain, const Sound&) noexcept;
    void throwHit(int part) noexcept; // after hit, before first mix
    void mix(const Pattern&, int tempo, const int* mute, const double* levels,
             const double* model, double& left, double& right) noexcept;
    static const char* name(int id) noexcept;
private:
    struct State;
    std::unique_ptr<State> s;
};
} // namespace emx
