/* SPDX-License-Identifier: GPL-3.0-only */
#include "DistrhoPlugin.hpp"
#include "DistrhoPluginInfo.h"
#include "Params.hpp"

#include <cmath>
#include <cstring>

START_NAMESPACE_DISTRHO

class DispositionPlugin : public Plugin
{
    dr_engine fEngine;
    dr_audio fAudio;
    float fValues[P_COUNT];
    uint32_t fPhase;
    float fLastL, fLastR, fNextL, fNextR;
    bool fDirty;

    void applyParams()
    {
        dr_params p = {};
        for (uint32_t i = 0; i < P_COUNT; i++)
            paramToDr(p, i, fValues[i]);
        dr_configure(&fEngine, p);
        fDirty = false;
    }

    static int32_t to24(float sample)
    {
        if (sample > 0.99999988f) sample = 0.99999988f;
        if (sample < -1.0f) sample = -1.0f;
        return (int32_t)std::lrintf(sample * 8388607.0f);
    }

public:
    DispositionPlugin()
        : Plugin(P_COUNT, 0, 0),
          fPhase(0), fLastL(0), fLastR(0), fNextL(0), fNextR(0), fDirty(true)
    {
        for (uint32_t i = 0; i < P_COUNT; i++)
            fValues[i] = paramSpec(i).def;
        std::memset(&fEngine, 0, sizeof(fEngine));
        std::memset(&fAudio, 0, sizeof(fAudio));
    }

    const char* getLabel() const override { return "Disposition"; }
    const char* getDescription() const override
    {
        return "Ambient micro-looper: capture, overdub, Tape/Stretch/Env playback, Wet effects.";
    }
    const char* getMaker() const override { return "Disposition"; }
    const char* getHomePage() const override
    {
        return "https://github.com/guysoft/disposition-mvave-blackbox-pedal";
    }
    const char* getLicense() const override { return "GPL-3.0-only"; }
    uint32_t getVersion() const override { return d_version(0, 6, 0); }

    void initParameter(uint32_t index, Parameter& parameter) override
    {
        const ParamSpec spec = paramSpec(index);
        parameter.name = spec.name;
        parameter.symbol = spec.symbol;
        parameter.hints = kParameterIsAutomatable | (spec.integer ? kParameterIsInteger : 0);
        parameter.ranges.min = spec.min;
        parameter.ranges.max = spec.max;
        parameter.ranges.def = spec.def;
    }

    float getParameterValue(uint32_t index) const override
    {
        return index < P_COUNT ? fValues[index] : 0.0f;
    }

    void setParameterValue(uint32_t index, float value) override
    {
        if (index >= P_COUNT) return;
        fValues[index] = value;
        fDirty = true;
    }

    void activate() override
    {
        dr_init(&fEngine);
        std::memset(&fAudio, 0, sizeof(fAudio));
        fPhase = 0;
        fLastL = fLastR = fNextL = fNextR = 0.0f;
        fDirty = true;
    }

    void run(const float** inputs, float** outputs, uint32_t frames) override
    {
        if (fDirty) applyParams();
        const double sampleRate = getSampleRate();
        const uint32_t tick = DR_CODEC_RATE;
        for (uint32_t i = 0; i < frames; i++) {
            const float in = (inputs != nullptr && inputs[0] != nullptr) ? inputs[0][i] : 0.0f;
            fPhase += tick;
            while ((double)fPhase >= sampleRate) {
                fPhase -= (uint32_t)sampleRate;
                fLastL = fNextL;
                fLastR = fNextR;
                const dr_frame f = dr_audio_frame(&fAudio, &fEngine, to24(in), 32768, 1);
                fNextL = (float)f.left / 8388608.0f;
                fNextR = (float)f.right / 8388608.0f;
            }
            const float t = (float)((double)fPhase / sampleRate);
            outputs[0][i] = fLastL + (fNextL - fLastL) * t;
            if (outputs[1] != nullptr)
                outputs[1][i] = fLastR + (fNextR - fLastR) * t;
        }
    }
};

Plugin* createPlugin()
{
    return new DispositionPlugin();
}

END_NAMESPACE_DISTRHO
