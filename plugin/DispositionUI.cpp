/* SPDX-License-Identifier: GPL-3.0-only */
#include "DistrhoUI.hpp"
#include "DistrhoPluginInfo.h"
#include "Params.hpp"
extern "C" {
#include "firmware/pedal/controls.h"
}

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>

START_NAMESPACE_DISTRHO

namespace {

constexpr float kPi = 3.14159265358979f;

struct Rect {
    float x, y, w, h;
    bool inside(double px, double py) const
    {
        return px >= x && px <= x + w && py >= y && py <= y + h;
    }
};

const Rect kKnobHit[6] = {
    {64, 74, 112, 112}, {274, 74, 112, 112}, {484, 74, 112, 112},
    {64, 224, 112, 112}, {274, 224, 112, 112}, {484, 224, 112, 112},
};
const float kKnobCx[6] = {120, 330, 540, 120, 330, 540};
const float kKnobCy[6] = {130, 130, 130, 280, 280, 280};
const char* const kKnobLabel[6] = {"ECHO", "MIX", "SIZE", "VERB", "CLOCK", "SPRAY"};

const Rect kLeftButton = {24, 530, 330, 64};
const Rect kRightButton = {366, 530, 330, 64};

const Rect kWetButtons[4] = {{120, 356, 110, 26}, {236, 356, 110, 26}, {352, 356, 110, 26}, {468, 356, 110, 26}};
const Rect kLoopButtons[3] = {{120, 396, 110, 26}, {236, 396, 110, 26}, {352, 396, 110, 26}};
const Rect kRouteButtons[3] = {{120, 436, 110, 26}, {236, 436, 110, 26}, {352, 436, 110, 26}};
const Rect kDipButtons[3] = {{24, 482, 150, 28}, {190, 482, 150, 28}, {356, 482, 150, 28}};

double nowSeconds()
{
    using clock = std::chrono::steady_clock;
    static const clock::time_point start = clock::now();
    return std::chrono::duration<double>(clock::now() - start).count();
}

} // namespace

class DispositionUI : public UI
{
    dc_state fState;
    float fPushed[P_COUNT];
    uint16_t fHeld;
    uint16_t fInjected;
    double fInjectUntil;
    double fLastTick;
    int fDragKnob;
    double fDragY;

    void pushParams()
    {
        for (uint32_t i = 0; i < P_COUNT; i++) {
            const float value = paramFromDr(fState.params, i);
            if (value != fPushed[i]) {
                fPushed[i] = value;
                setParameterValue(i, value);
            }
        }
    }

    void label(float x, float y, const char* s) { text(x, y, s, nullptr); }

    void inject(uint16_t key, double milliseconds = 30.0)
    {
        fInjected = key;
        fInjectUntil = nowSeconds() + milliseconds / 1000.0;
    }

    float knobNorm(int knob) const
    {
        const uint32_t effective = dc_parameter(&fState.params, dc_panel_knobs[knob]);
        const ParamSpec spec = paramSpec(paramIndexForDr(effective));
        const float value = paramFromDr(fState.params, paramIndexForDr(effective));
        const float range = spec.max - spec.min;
        return range > 0.0f ? (value - spec.min) / range : 0.0f;
    }

    void stepEncoder(int32_t steps)
    {
        if (!steps) return;
        dc_tick(&fState, fHeld, steps);
        pushParams();
        repaint();
    }

public:
    DispositionUI()
        : UI(DISTRHO_UI_DEFAULT_WIDTH, DISTRHO_UI_DEFAULT_HEIGHT),
          fHeld(0), fInjected(0), fInjectUntil(0), fLastTick(0), fDragKnob(-1), fDragY(0)
    {
        dc_init(&fState, defaultParams());
        fState.view = DC_PEDAL_VIEW;
        fState.selected = dc_panel_knobs[0];
        for (uint32_t i = 0; i < P_COUNT; i++)
            fPushed[i] = paramSpec(i).def;
    }

    void parameterChanged(uint32_t index, float value) override
    {
        if (index >= P_COUNT) return;
        paramToDr(fState.params, index, value);
        fPushed[index] = paramFromDr(fState.params, index);
        repaint();
    }

    void uiIdle() override
    {
        const double t = nowSeconds();
        if (fLastTick == 0.0) { fLastTick = t; return; }
        const double elapsed = t - fLastTick;
        if (elapsed < 0.001) return;
        fLastTick = t;
        uint32_t ticks = (uint32_t)(elapsed * 1000.0);
        if (ticks > 50u) ticks = 50u;
        uint16_t raw = fHeld;
        if (fInjected && t < fInjectUntil) raw = (uint16_t)(raw | fInjected);
        else fInjected = 0;
        int changed = 0;
        for (uint32_t i = 0; i < ticks; i++)
            changed |= dc_tick(&fState, raw, 0);
        for (uint32_t i = 0; i < P_COUNT; i++) {
            const float value = paramFromDr(fState.params, i);
            if (value != fPushed[i]) { fPushed[i] = value; setParameterValue(i, value); changed = 1; }
        }
        if (changed) repaint();
    }

    void onNanoDisplay() override
    {
        const float w = (float)getWidth(), h = (float)getHeight();
        beginPath();
        rect(0, 0, w, h);
        fillColor(18, 19, 24);
        fill();

        beginPath();
        rect(0, 0, w, 52);
        fillColor(28, 30, 38);
        fill();

        textAlign(ALIGN_LEFT | ALIGN_MIDDLE);
        fontSize(24.0f);
        fillColor(159, 246, 201);
        label(24, 27, "DISPOSITION");

        const dr_params& p = fState.params;
        char status[64];
        std::snprintf(status, sizeof status, "%s%s",
                      p.overdub ? "OVERDUB" : p.frozen ? "HELD" : "LISTENING",
                      p.frozen && fState.loop_layered ? "  ·  LAYERED" : "");
        textAlign(ALIGN_RIGHT | ALIGN_MIDDLE);
        fontSize(15.0f);
        fillColor(p.overdub ? 255, 176, 77 : p.frozen ? 159, 246, 201 : 138, 141, 153);
        label(w - 24, 27, status);

        for (int i = 0; i < 6; i++) {
            const float cx = kKnobCx[i], cy = kKnobCy[i], r = 46.0f;
            const float norm = knobNorm(i);
            const bool selected = fState.panel_switch == 0 && fState.selected == dc_panel_knobs[i];
            beginPath();
            arc(cx, cy, r, 0.75f * kPi, 2.25f * kPi, CW);
            strokeWidth(7.0f);
            strokeColor(44, 47, 58);
            stroke();
            beginPath();
            arc(cx, cy, r, 0.75f * kPi, 0.75f * kPi + 1.5f * kPi * norm, CW);
            strokeWidth(7.0f);
            strokeColor(selected ? 255, 176, 77 : 159, 246, 201);
            stroke();
            beginPath();
            circle(cx, cy, 3.0f);
            fillColor(selected ? 255, 176, 77 : 200, 204, 214);
            fill();
            textAlign(ALIGN_CENTER | ALIGN_TOP);
            fontSize(14.0f);
            fillColor(selected ? 255, 176, 77 : 200, 204, 214);
            label(cx, cy + 64, kKnobLabel[i]);
            char value[24];
            dc_value(value, &p, dc_parameter(&p, dc_panel_knobs[i]));
            fontSize(13.0f);
            fillColor(138, 141, 153);
            label(cx, cy + 82, value);
        }

        const char* const wetNames[4] = {"REVERB", "DELAY", "SLIP", "BASELINE"};
        const char* const loopNames[4] = {"ENV", "STRETCH", "TAPE", "GRAINS"};
        const char* const routeNames[3] = {"INPUT", "BOTH", "LOOP"};
        const int wetCount = p.shared_clock ? 3 : 4;
        const int loopCount = p.shared_clock ? 3 : 2;
        const int wetIndex = p.shared_clock ? (int)dc_wet_index(p.wet_mode) : (int)p.wet_mode;
        const int loopIndex = p.shared_clock ? (int)dc_loop_index(p.loop_mode) : (int)p.loop_mode;

        textAlign(ALIGN_LEFT | ALIGN_MIDDLE);
        fontSize(13.0f);
        fillColor(138, 141, 153);
        label(24, 369, "WET");
        label(24, 409, "LOOP");
        label(24, 449, "ROUTE");
        for (int i = 0; i < wetCount; i++) {
            const Rect& r = kWetButtons[i];
            beginPath(); roundedRect(r.x, r.y, r.w, r.h, 6);
            fillColor(i == wetIndex ? 159 : 40, i == wetIndex ? 246 : 43, i == wetIndex ? 201 : 54);
            fill();
            textAlign(ALIGN_CENTER | ALIGN_MIDDLE);
            fillColor(i == wetIndex ? 20 : 200, i == wetIndex ? 24 : 204, i == wetIndex ? 30 : 214);
            label(r.x + r.w / 2, r.y + r.h / 2, wetNames[i]);
        }
        for (int i = 0; i < loopCount; i++) {
            const Rect& r = kLoopButtons[i];
            beginPath(); roundedRect(r.x, r.y, r.w, r.h, 6);
            fillColor(i == loopIndex ? 159 : 40, i == loopIndex ? 246 : 43, i == loopIndex ? 201 : 54);
            fill();
            textAlign(ALIGN_CENTER | ALIGN_MIDDLE);
            fillColor(i == loopIndex ? 20 : 200, i == loopIndex ? 24 : 204, i == loopIndex ? 30 : 214);
            label(r.x + r.w / 2, r.y + r.h / 2, loopNames[i]);
        }
        for (int i = 0; i < 3; i++) {
            const Rect& r = kRouteButtons[i];
            beginPath(); roundedRect(r.x, r.y, r.w, r.h, 6);
            fillColor(i == (int)p.routing ? 159 : 40, i == (int)p.routing ? 246 : 43, i == (int)p.routing ? 201 : 54);
            fill();
            textAlign(ALIGN_CENTER | ALIGN_MIDDLE);
            fillColor(i == (int)p.routing ? 20 : 200, i == (int)p.routing ? 24 : 204, i == (int)p.routing ? 30 : 214);
            label(r.x + r.w / 2, r.y + r.h / 2, routeNames[i]);
        }

        const bool dips[3] = {fState.latch != 0, p.miso != 0, p.spread != 0};
        const char* const dipNames[3] = {"LATCH", "MISO", "SPREAD"};
        for (int i = 0; i < 3; i++) {
            const Rect& r = kDipButtons[i];
            beginPath(); roundedRect(r.x, r.y, r.w, r.h, 6);
            fillColor(40, 43, 54);
            fill();
            if (dips[i]) { beginPath(); roundedRect(r.x, r.y, r.w, r.h, 6); fillColor(159, 246, 201); fill(); }
            textAlign(ALIGN_CENTER | ALIGN_MIDDLE);
            fillColor(dips[i] ? 20 : 200, dips[i] ? 24 : 204, dips[i] ? 30 : 214);
            label(r.x + r.w / 2, r.y + r.h / 2, dipNames[i]);
        }

        const Rect* foot[2] = {&kLeftButton, &kRightButton};
        for (int i = 0; i < 2; i++) {
            const Rect& r = *foot[i];
            const bool down = (i == 0 ? fHeld & (1u << DC_LEFT) : fHeld & (1u << DC_RIGHT)) != 0;
            beginPath(); roundedRect(r.x, r.y, r.w, r.h, 10);
            fillColor(down ? 54 : 38, down ? 58 : 41, down ? 72 : 52);
            fill();
            textAlign(ALIGN_CENTER | ALIGN_MIDDLE);
            fontSize(20.0f);
            fillColor(i == 0 ? 159 : 255, i == 0 ? 246 : 176, i == 0 ? 201 : 77);
            label(r.x + r.w / 2, r.y + 24, i == 0 ? "▼  WET / YES" : "▲  CAPTURE / NO");
            fontSize(12.0f);
            fillColor(138, 141, 153);
            label(r.x + r.w / 2, r.y + 48, i == 0 ? "wet return on / off" : "tap holds · hold overdubs");
        }

        if (fState.confirm_ms) {
            beginPath(); rect(0, 0, w, h); fillColor(0, 0, 0, 190); fill();
            beginPath(); roundedRect(120, 190, 480, 240, 14); fillColor(28, 30, 38); fill();
            textAlign(ALIGN_CENTER | ALIGN_TOP);
            fontSize(26.0f);
            fillColor(255, 91, 91);
            label(360, 222, "DELETE LAYERED LOOP?");
            fontSize(14.0f);
            fillColor(200, 204, 214);
            label(360, 262, "The loop keeps playing. YES resumes listening and replaces it.");
            const float fraction = (float)fState.confirm_ms / (float)DC_CONFIRM_MS;
            beginPath(); roundedRect(150, 292, 420, 6, 3); fillColor(54, 58, 72); fill();
            beginPath(); roundedRect(150, 292, 420 * fraction, 6, 3); fillColor(159, 246, 201); fill();
            const Rect yes = {150, 330, 180, 56}, no = {390, 330, 180, 56};
            beginPath(); roundedRect(yes.x, yes.y, yes.w, yes.h, 10); fillColor(159, 246, 201); fill();
            beginPath(); roundedRect(no.x, no.y, no.w, no.h, 10); fillColor(64, 68, 84); fill();
            textAlign(ALIGN_CENTER | ALIGN_MIDDLE);
            fontSize(20.0f);
            fillColor(20, 24, 30);
            label(yes.x + yes.w / 2, yes.y + yes.h / 2, "YES");
            fillColor(220, 224, 234);
            label(no.x + no.w / 2, no.y + no.h / 2, "NO");
        }
    }

    bool onMouse(const MouseEvent& ev) override
    {
        if (ev.button != 1) return false;
        const double x = ev.pos.getX(), y = ev.pos.getY();

        if (fState.confirm_ms) {
            const Rect yes = {150, 330, 180, 56}, no = {390, 330, 180, 56};
            if (ev.press && yes.inside(x, y)) inject(1u << DC_LEFT, 60);
            else if (ev.press && no.inside(x, y)) inject(1u << DC_RIGHT, 60);
            return true;
        }

        if (!ev.press) {
            fHeld = 0;
            fDragKnob = -1;
            return true;
        }
        if (kLeftButton.inside(x, y)) { fHeld = (uint16_t)(1u << DC_LEFT); return true; }
        if (kRightButton.inside(x, y)) { fHeld = (uint16_t)(1u << DC_RIGHT); return true; }

        for (int i = 0; i < 6; i++) {
            if (kKnobHit[i].inside(x, y)) {
                fDragKnob = i;
                fDragY = y;
                fState.panel_switch = 0;
                fState.selected = dc_panel_knobs[i];
                repaint();
                return true;
            }
        }
        const dr_params& p = fState.params;
        const int wetCount = p.shared_clock ? 3 : 4;
        for (int i = 0; i < wetCount; i++)
            if (kWetButtons[i].inside(x, y)) {
                static const uint8_t shared[3] = {DR_WET_REVERB, DR_WET_DELAY, DR_WET_SLIP};
                fState.params.wet_mode = p.shared_clock ? shared[i] : (uint8_t)i;
                fState.panel_switch = 0;
                pushParams(); repaint(); return true;
            }
        const int loopCount = p.shared_clock ? 3 : 2;
        for (int i = 0; i < loopCount; i++)
            if (kLoopButtons[i].inside(x, y)) {
                static const uint8_t shared[3] = {DR_LOOP_ENV, DR_LOOP_STRETCH, DR_LOOP_TAPE};
                fState.params.loop_mode = p.shared_clock ? shared[i] : (uint8_t)i;
                fState.panel_switch = 0;
                pushParams(); repaint(); return true;
            }
        for (int i = 0; i < 3; i++)
            if (kRouteButtons[i].inside(x, y)) {
                fState.params.routing = (uint8_t)i;
                fState.panel_switch = 0;
                pushParams(); repaint(); return true;
            }
        if (kDipButtons[0].inside(x, y)) {
            fState.latch ^= 1u;
            fState.overdub_latched = fState.params.overdub = 0;
            pushParams(); repaint(); return true;
        }
        if (kDipButtons[1].inside(x, y)) {
            fState.params.miso ^= 1u;
            pushParams(); repaint(); return true;
        }
        if (kDipButtons[2].inside(x, y)) {
            fState.params.spread ^= 1u;
            pushParams(); repaint(); return true;
        }
        return false;
    }

    bool onMotion(const MotionEvent& ev) override
    {
        if (fDragKnob < 0) return false;
        const double dy = fDragY - ev.pos.getY();
        const int32_t steps = (int32_t)(dy / 8.0);
        if (!steps) return true;
        fDragY += steps * 8.0;
        stepEncoder(steps);
        return true;
    }

    bool onScroll(const ScrollEvent& ev) override
    {
        const double x = ev.pos.getX(), y = ev.pos.getY();
        for (int i = 0; i < 6; i++) {
            if (!kKnobHit[i].inside(x, y)) continue;
            fState.panel_switch = 0;
            fState.selected = dc_panel_knobs[i];
            stepEncoder(ev.delta.getY() < 0 ? 1 : -1);
            return true;
        }
        return false;
    }

    bool onKeyboard(const KeyboardEvent& ev) override
    {
        if (ev.key == ' ') {
            if (ev.press) fHeld = (uint16_t)(1u << DC_RIGHT);
            else if (fHeld == (1u << DC_RIGHT)) fHeld = 0;
            return true;
        }
        if (ev.key == 'w' || ev.key == 'W') {
            if (ev.press) fHeld = (uint16_t)(1u << DC_LEFT);
            else if (fHeld == (1u << DC_LEFT)) fHeld = 0;
            return true;
        }
        if (ev.press && (ev.key == 0xff51 || ev.key == 0xff52 || ev.key == 0xff53 || ev.key == 0xff54)) {
            const int32_t step = (ev.key == 0xff52 || ev.key == 0xff53) ? 1 : -1;
            stepEncoder(step);
            return true;
        }
        return false;
    }
};

UI* createUI()
{
    return new DispositionUI();
}

END_NAMESPACE_DISTRHO
