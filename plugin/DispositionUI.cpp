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
using DGL_NAMESPACE::Color;

// Performance-screen colors from firmware/ui/pedal_view.c.
const Color kWet(1, 247, 242), kShared(255, 204, 120), kLoop(240, 145, 218);
const Color kFocus(255, 225, 81), kMint(111, 247, 187);
const Color kInk(240, 237, 242), kDim(177, 177, 185);
const Color kPanel(3, 15, 24), kKey(7, 31, 43), kKeyEdge(52, 84, 100);

struct Rect {
    float x, y, w, h;
    bool inside(double px, double py) const
    {
        return px >= x && px <= x + w && py >= y && py <= y + h;
    }
};

const float kKnobCx[6] = {150, 360, 570, 150, 360, 570};
const float kKnobCy[6] = {130, 130, 130, 254, 254, 254};

bool knobHit(int knob, double x, double y)
{
    return Rect{kKnobCx[knob] - 52, kKnobCy[knob] - 43, 104, 116}.inside(x, y);
}

const Rect kLeftButton = {24, 524, 330, 70};
const Rect kRightButton = {366, 524, 330, 70};

const Rect kWetButtons[4] = {{105, 365, 110, 27}, {225, 365, 110, 27}, {345, 365, 110, 27}, {465, 365, 110, 27}};
const Rect kLoopButtons[3] = {{105, 400, 110, 27}, {225, 400, 110, 27}, {345, 400, 110, 27}};
const Rect kRouteButtons[3] = {{105, 435, 110, 27}, {225, 435, 110, 27}, {345, 435, 110, 27}};
const Rect kDipButtons[3] = {{105, 473, 110, 27}, {225, 473, 110, 27}, {345, 473, 110, 27}};

double nowSeconds()
{
    using clock = std::chrono::steady_clock;
    static const clock::time_point start = clock::now();
    return std::chrono::duration<double>(clock::now() - start).count();
}

} // namespace

class DispositionUI : public UI
{
    enum class DragAxis { None, Horizontal, Vertical };

    dc_state fState;
    float fPushed[P_COUNT];
    uint16_t fHeld;
    uint16_t fInjected;
    double fInjectUntil;
    double fLastTick;
    int fDragKnob;
    DragAxis fDragAxis;
    double fDragX, fDragY;
    int fDragParam;

    void finishDrag()
    {
        if (fDragParam >= 0)
            editParameter(static_cast<uint32_t>(fDragParam), false);
        fDragParam = fDragKnob = -1;
        fDragAxis = DragAxis::None;
    }

    void pushParams(bool encoder = false)
    {
        for (uint32_t i = 0; i < P_COUNT; i++) {
            const float value = paramFromDr(fState.params, i);
            if (value != fPushed[i]) {
                const bool dragging = encoder && fDragKnob >= 0;
                if (encoder && static_cast<int>(i) != fDragParam) {
                    if (dragging && fDragParam >= 0)
                        editParameter(static_cast<uint32_t>(fDragParam), false);
                    editParameter(i, true);
                    if (dragging) {
                        fDragParam = static_cast<int>(i);
                    }
                }
                fPushed[i] = value;
                setParameterValue(i, value);
                if (encoder && !dragging)
                    editParameter(i, false);
            }
        }
    }

    void label(float x, float y, const char* s) { text(x, y, s, nullptr); }

    void panel(const Rect& r, float radius, const Color& face, const Color& edge)
    {
        beginPath();
        roundedRect(r.x, r.y, r.w, r.h, radius);
        fillColor(face);
        fill();
        strokeWidth(1.0f);
        strokeColor(edge);
        stroke();
    }

    void choice(const Rect& r, const char* name, bool active, const Color& accent)
    {
        panel(r, 5, active ? accent : kKey, active ? accent : kKeyEdge);
        textAlign(ALIGN_CENTER | ALIGN_MIDDLE);
        fontSize(12.0f);
        fillColor(active ? kPanel : kInk);
        label(r.x + r.w / 2, r.y + r.h / 2, name);
    }

    void led(float cx, bool on, const Color& accent, const char* name)
    {
        beginPath();
        circle(cx, 27.0f, 6.5f);
        fillColor(on ? accent : Color(9, 20, 28));
        fill();
        if (on) {
            beginPath();
            circle(cx, 27.0f, 10.0f);
            strokeWidth(1.5f);
            strokeColor(accent);
            stroke();
        } else {
            strokeWidth(1.0f);
            strokeColor(kKeyEdge);
            stroke();
        }
        textAlign(ALIGN_CENTER | ALIGN_MIDDLE);
        fontSize(8.5f);
        fillColor(on ? accent : kDim);
        label(cx, 47.0f, name);
    }

    void inject(uint16_t key, double milliseconds = 30.0)
    {
        fInjected = key;
        fInjectUntil = nowSeconds() + milliseconds / 1000.0;
    }

    float knobNorm(uint32_t parameter) const
    {
        const dr_params& p = fState.params;
        if (parameter == DR_CLOCK) {
            if (p.shared_clock || p.loop_mode == DR_LOOP_TAPE)
                return (float)p.tape_clock / (DR_TAPE_CLOCKS - 1);
            return p.clock_milli == 500 ? 0.0f : p.clock_milli == 2000 ? 1.0f : 0.5f;
        }
        const uint32_t index = paramIndexForDr(parameter);
        const ParamSpec spec = paramSpec(index);
        const float value = paramFromDr(p, index);
        const float range = spec.max - spec.min;
        return range > 0.0f ? (value - spec.min) / range : 0.0f;
    }

    void stepEncoder(int32_t steps)
    {
        if (!steps) return;
        dc_tick(&fState, fHeld, steps);
        pushParams(true);
        repaint();
    }

public:
    DispositionUI()
        : UI(DISTRHO_UI_DEFAULT_WIDTH, DISTRHO_UI_DEFAULT_HEIGHT),
          fHeld(0), fInjected(0), fInjectUntil(0), fLastTick(0),
          fDragKnob(-1), fDragAxis(DragAxis::None), fDragX(0), fDragY(0), fDragParam(-1)
    {
        loadSharedResources();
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
        fontFace(NANOVG_DEJAVU_SANS_TTF);
        const float w = (float)getWidth(), h = (float)getHeight();
        beginPath();
        rect(0, 0, w, h);
        fillPaint(linearGradient(0, 0, 0, 640, Color(10, 10, 20), kPanel));
        fill();
        panel({1, 1, 718, 638}, 12, Color(0, 0, 0, 0.0f), Color(158, 72, 141));
        panel({20, 14, 680, 46}, 8, Color(7, 34, 45), kKeyEdge);

        textAlign(ALIGN_LEFT | ALIGN_MIDDLE);
        fontSize(22.0f);
        fillColor(kMint);
        label(35, 37, "DISPOSITION");

        const dr_params& p = fState.params;
        char status[64];
        std::snprintf(status, sizeof status, "%s%s",
                      p.overdub ? "OVERDUB" : p.frozen ? "HELD" : "LISTENING",
                      p.frozen && fState.loop_layered ? "  ·  LAYERED" : "");
        textAlign(ALIGN_RIGHT | ALIGN_MIDDLE);
        fontSize(13.0f);
        fillColor(p.overdub ? kFocus : p.frozen ? kMint : kInk);
        label(548, 37, status);
        /* State lives on the LEDs, never on the momentary buttons. */
        led(584, p.frozen != 0, kMint, "LOOP");
        led(626, p.overdub != 0, kFocus, "DUB");
        const bool wetOn = !p.wet_off && !p.bypass;
        led(668, wetOn, kWet, wetOn && p.wet_mode != DR_WET_BASELINE &&
            p.wet_frozen ? "HOLD" : "WET");

        const Color accents[] = {kWet, kShared, kLoop};
        const char* const columns[] = {"WET", "SHARED", "LOOP"};
        textAlign(ALIGN_CENTER | ALIGN_MIDDLE);
        fontSize(11.0f);
        for (int i = 0; i < 3; i++) {
            fillColor(accents[i]);
            label(kKnobCx[i], 74, columns[i]);
        }

        for (int i = 0; i < 6; i++) {
            const float cx = kKnobCx[i], cy = kKnobCy[i];
            const uint32_t parameter = dc_parameter(&p, dc_panel_knobs[i]);
            const bool selected = fState.panel_switch == 0 && fState.selected == dc_panel_knobs[i];
            if (selected)
                panel({cx - 61, cy - 46, 122, 110}, 7, Color(0, 0, 0, 0.0f), kFocus);
            beginPath();
            circle(cx, cy, 40);
            fillColor(17, 8, 29);
            fill();
            strokeWidth(4.0f);
            strokeColor(selected ? kFocus : accents[i % 3]);
            stroke();
            beginPath();
            circle(cx, cy, 33);
            fillPaint(linearGradient(cx - 24, cy - 24, cx + 24, cy + 24,
                                     Color(172, 63, 111), Color(74, 19, 55)));
            fill();
            strokeWidth(2.0f);
            strokeColor(152, 58, 102);
            stroke();
            beginPath();
            arc(cx, cy, 29, 1.20f * kPi, 1.34f * kPi, CW);
            strokeColor(254, 164, 161);
            stroke();
            const float angle = (0.75f + 1.5f * knobNorm(parameter)) * kPi;
            const float dx = std::cos(angle), dy = std::sin(angle);
            beginPath();
            moveTo(cx + 5 * dx, cy + 5 * dy);
            lineTo(cx + 32 * dx, cy + 32 * dy);
            strokeWidth(3.0f);
            strokeColor(238, 233, 233);
            stroke();
            textAlign(ALIGN_CENTER | ALIGN_MIDDLE);
            fontSize(14.0f);
            fillColor(kInk);
            label(cx, cy + 54, paramSpec(paramIndexForDr(parameter)).name);
            char value[24];
            dc_value(value, &p, parameter);
            fontSize(13.0f);
            fillColor(kDim);
            label(cx, cy + 71, value);
        }

        const char* const wetNames[4] = {"REVERB", "DELAY", "SLIP", "BASELINE"};
        const char* const loopNames[4] = {"ENV", "STRETCH", "TAPE", "GRAINS"};
        const char* const routeNames[3] = {"INPUT", "BOTH", "LOOP"};
        const int wetCount = p.shared_clock ? 3 : 4;
        const int loopCount = p.shared_clock ? 3 : 2;
        const int wetIndex = p.shared_clock ? (int)dc_wet_index(p.wet_mode) : (int)p.wet_mode;
        const int loopIndex = p.shared_clock ? (int)dc_loop_index(p.loop_mode) : (int)p.loop_mode;

        beginPath(); moveTo(24, 354); lineTo(696, 354);
        strokeWidth(1.0f); strokeColor(86, 48, 113); stroke();
        textAlign(ALIGN_LEFT | ALIGN_MIDDLE);
        fontSize(12.0f);
        fillColor(kDim);
        label(25, 379, "WET");
        label(25, 414, "LOOP");
        label(25, 449, "ROUTE");
        label(25, 487, "DIP");
        for (int i = 0; i < wetCount; i++)
            choice(kWetButtons[i], wetNames[i], i == wetIndex, kWet);
        for (int i = 0; i < loopCount; i++)
            choice(kLoopButtons[i], loopNames[i], i == loopIndex, kLoop);
        for (int i = 0; i < 3; i++)
            choice(kRouteButtons[i], routeNames[i], i == (int)p.routing, kShared);

        const bool dips[3] = {fState.latch != 0, p.miso != 0, p.spread != 0};
        const char* const dipNames[3] = {"LATCH", "MISO", "SPREAD"};
        for (int i = 0; i < 3; i++)
            choice(kDipButtons[i], dipNames[i], dips[i], kMint);

        const Rect* foot[2] = {&kLeftButton, &kRightButton};
        for (int i = 0; i < 2; i++) {
            const Rect& r = *foot[i];
            const bool down = (i == 0 ? fHeld & (1u << DC_LEFT) : fHeld & (1u << DC_RIGHT)) != 0;
            panel(r, 8, down ? Color(4, 17, 25) : kKey, kKeyEdge);
            textAlign(ALIGN_CENTER | ALIGN_MIDDLE);
            fontSize(17.0f);
            fillColor(down ? kDim : kInk);
            label(r.x + r.w / 2, r.y + 30, i == 0 ? "▼  WET / YES" : "▲  CAPTURE / NO");
            fontSize(12.0f);
            fillColor(kDim);
            label(r.x + r.w / 2, r.y + 51, i == 0 ? "Tap to bypass · hold to freeze" : "Tap to hold · hold to overdub");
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
        if (!ev.press) finishDrag();

        if (fState.confirm_ms) {
            const Rect yes = {150, 330, 180, 56}, no = {390, 330, 180, 56};
            if (ev.press && yes.inside(x, y)) inject(1u << DC_LEFT, 60);
            else if (ev.press && no.inside(x, y)) inject(1u << DC_RIGHT, 60);
            if (!ev.press) fHeld = 0;
            return true;
        }

        if (!ev.press) {
            fHeld = 0;
            return true;
        }
        if (kLeftButton.inside(x, y)) { fHeld = (uint16_t)(1u << DC_LEFT); return true; }
        if (kRightButton.inside(x, y)) { fHeld = (uint16_t)(1u << DC_RIGHT); return true; }

        for (int i = 0; i < 6; i++) {
            if (knobHit(i, x, y)) {
                fDragKnob = i;
                fDragX = x;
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
                dc_set_wet_mode(&fState, p.shared_clock ? shared[i] : (uint8_t)i);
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
            fState.params.wet_frozen = 0;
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
        constexpr double pixelsPerStep = 8.0;
        const double dx = ev.pos.getX() - fDragX;
        const double dy = fDragY - ev.pos.getY();
        if (fDragAxis == DragAxis::None) {
            if (std::fabs(dx) < pixelsPerStep && std::fabs(dy) < pixelsPerStep) return true;
            fDragAxis = std::fabs(dx) > std::fabs(dy) ? DragAxis::Horizontal : DragAxis::Vertical;
        }
        const bool horizontal = fDragAxis == DragAxis::Horizontal;
        const int32_t steps = (int32_t)((horizontal ? dx : dy) / pixelsPerStep);
        if (!steps) return true;
        if (horizontal) fDragX += steps * pixelsPerStep;
        else fDragY -= steps * pixelsPerStep;
        stepEncoder(steps);
        return true;
    }

    bool onScroll(const ScrollEvent& ev) override
    {
        const double x = ev.pos.getX(), y = ev.pos.getY();
        for (int i = 0; i < 6; i++) {
            if (!knobHit(i, x, y)) continue;
            if (fDragKnob >= 0 || ev.delta.getY() == 0) return true;
            fState.panel_switch = 0;
            fState.selected = dc_panel_knobs[i];
            stepEncoder(ev.delta.getY() > 0 ? 1 : -1);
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
