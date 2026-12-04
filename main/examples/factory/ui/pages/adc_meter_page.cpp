#include "common.h"

#include <cmath>
#include <device.hpp>

/* 480x222 landscape instrument panel. Scales use the theoretical 3.3 V
 * pad limit, not guaranteed analog accuracy. FIN_VO remains volts, not Hz. */
namespace {
constexpr float kAdcPadFullScaleV = 3.3f;
constexpr float kVoltageFullScaleV = kAdcPadFullScaleV * 147.0f / 47.0f;
constexpr float kCurrentFullScaleMa = kAdcPadFullScaleV * 1000.0f / 160.0f;
// Display-only zero suppression in connector volts / milliamps. The higher
// release thresholds prevent noise around zero from repeatedly moving the dial.
constexpr float kVoltageZeroEnterV = 0.03f;
constexpr float kVoltageZeroReleaseV = 0.05f;
constexpr float kCurrentZeroEnterMa = 0.05f;
constexpr float kCurrentZeroReleaseMa = 0.10f;
// FIN_VO pad volts, equivalent to about 31.7 / 52.8 Hz with this LM331 network.
constexpr float kLm331ZeroEnterV = 0.03f;
constexpr float kLm331ZeroReleaseV = 0.05f;
// LM331 network on the board: VO = Fin * 2.09 * (RL / RS) * (Rt * Ct).
constexpr float kLm331RlOhms = 100000.0f;
constexpr float kLm331RsOhms = 15000.0f;
constexpr float kLm331RtOhms = 6800.0f;
constexpr float kLm331CtFarads = 10.0e-9f;
constexpr float kLm331VoltsPerHz = 2.09f * (kLm331RlOhms / kLm331RsOhms) *
                                   (kLm331RtOhms * kLm331CtFarads);
// Board calibration knobs. Leave these at their theoretical defaults until
// two measured frequency/voltage points are available. For two points:
//   gain = (F2 - F1) / (V2 - V1) * kLm331VoltsPerHz
//   offset = V1 - F1 * kLm331VoltsPerHz / gain
// Then set the measured voltage offset and gain correction below.
constexpr float kLm331VoltageOffsetV = 0.0f;
constexpr float kLm331GainCorrection = 1.0f;
constexpr std::uint16_t kLm331Samples = 64;
constexpr float kLm331FilterAlpha = 0.50f;
constexpr uint32_t kVoltage = 0x66D8FF;
constexpr uint32_t kCurrent = 0xC8F36A;
constexpr uint32_t kFrequency = 0xF1BE79;
constexpr uint32_t kPanel = 0x182127;
constexpr uint32_t kScale = 0x43545E;
constexpr uint32_t kWarning = 0xFFAA75;

struct Dial {
    lv_obj_t *face{};
    lv_obj_t *reading{};
    lv_obj_t *unit{};
    uint32_t color{};
    float full_scale{};
    int32_t position{}; // 0..1000, animated independently of the exact reading.
    bool valid{};
    bool over_range{};
    bool zero_latched{true};
};

Dial s_channels[6];
Dial s_frequency;
lv_obj_t *s_status;
lv_obj_t *s_frequency_hz;
float s_filtered_frequency_voltage = NAN;

lv_obj_t *label_at(lv_obj_t *parent, const char *text, const lv_font_t *font,
                   uint32_t color, int x, int y, int width)
{
    lv_obj_t *label = ui_label(parent, text, font, color);
    lv_obj_set_pos(label, x, y);
    lv_obj_set_width(label, width);
    lv_label_set_long_mode(label, LV_LABEL_LONG_CLIP);
    return label;
}

lv_obj_t *panel(lv_obj_t *root, int x, int y, int width, int height)
{
    lv_obj_t *obj = ui_surface(root, x, y, width, height, kPanel);
    lv_obj_set_style_radius(obj, 12, 0);
    lv_obj_set_style_border_width(obj, 1, 0);
    lv_obj_set_style_border_color(obj, lv_color_hex(0x2C3A43), 0);
    return obj;
}

void draw_arc(lv_layer_t *layer, lv_point_t center, int radius, int width,
              int start, int end, uint32_t color)
{
    lv_draw_arc_dsc_t arc;
    lv_draw_arc_dsc_init(&arc);
    arc.center = center;
    arc.radius = radius;
    arc.width = width;
    arc.start_angle = start;
    arc.end_angle = end;
    arc.color = lv_color_hex(color);
    arc.rounded = true;
    lv_draw_arc(layer, &arc);
}

lv_point_precise_t polar(lv_point_t center, int radius, int angle)
{
    return {static_cast<lv_value_precise_t>(center.x +
                radius * lv_trigo_cos(angle % 360) / LV_TRIGO_SIN_MAX),
            static_cast<lv_value_precise_t>(center.y +
                radius * lv_trigo_sin(angle % 360) / LV_TRIGO_SIN_MAX)};
}

void draw_dial(lv_event_t *event)
{
    auto *dial = static_cast<Dial *>(lv_event_get_user_data(event));
    lv_obj_t *obj = lv_event_get_target_obj(event);
    lv_layer_t *layer = lv_event_get_layer(event);
    lv_area_t area;
    lv_obj_get_coords(obj, &area);
    const int size = lv_obj_get_width(obj);
    const lv_point_t center = {area.x1 + size / 2, area.y1 + size / 2};
    const int radius = size / 2 - 5;
    const uint32_t ink = dial->over_range ? kWarning : dial->color;

    // A fine outer scale, a recessed inner ring and a 240-degree live sweep.
    draw_arc(layer, center, radius - 2, 3, 150, 390, 0x2C3A43);
    draw_arc(layer, center, radius - 9, 1, 150, 390, 0x26343D);
    for (int tick = 0; tick <= 20; ++tick) {
        const int angle = 150 + tick * 12;
        const bool major = tick % 5 == 0;
        lv_draw_line_dsc_t line;
        lv_draw_line_dsc_init(&line);
        line.p1 = polar(center, radius + 3, angle);
        line.p2 = polar(center, radius + (major ? -2 : 0), angle);
        line.width = 1;
        line.color = lv_color_hex(major ? static_cast<uint32_t>(UI_STATUS) : kScale);
        lv_draw_line(layer, &line);
    }
    if (!dial->valid)
        return; // Missing samples have no needle, rather than implying zero.

    const int angle = 150 + dial->position * 240 / 1000;
    if (dial->position > 0)
        draw_arc(layer, center, radius - 2, 3, 150, angle, ink);
    lv_draw_line_dsc_t needle;
    lv_draw_line_dsc_init(&needle);
    needle.p1 = polar(center, 3, angle + 180);
    needle.p2 = polar(center, radius - 6, angle);
    needle.width = 2;
    needle.color = lv_color_hex(ink);
    needle.round_end = true;
    lv_draw_line(layer, &needle);

    lv_draw_rect_dsc_t hub;
    lv_draw_rect_dsc_init(&hub);
    hub.bg_color = lv_color_hex(UI_TEXT);
    hub.radius = LV_RADIUS_CIRCLE;
    const lv_area_t hub_area = {center.x - 2, center.y - 2,
                                center.x + 2, center.y + 2};
    lv_draw_rect(layer, &hub, &hub_area);
}

void set_position(void *data, int32_t position)
{
    auto *dial = static_cast<Dial *>(data);
    dial->position = position;
    if (dial->face)
        lv_obj_invalidate(dial->face);
}

void delete_dial(lv_event_t *event)
{
    auto *dial = static_cast<Dial *>(lv_event_get_user_data(event));
    lv_anim_delete(dial, set_position);
    *dial = {};
}

void create_dial(lv_obj_t *parent, Dial &dial, int x, int y, int size,
                 uint32_t color, float full_scale)
{
    lv_anim_delete(&dial, set_position);
    dial = {};
    dial.color = color;
    dial.full_scale = full_scale;
    dial.face = ui_surface(parent, x, y, size, size, kPanel);
    lv_obj_set_style_bg_opa(dial.face, LV_OPA_TRANSP, 0);
    lv_obj_add_event_cb(dial.face, draw_dial, LV_EVENT_DRAW_MAIN, &dial);
    lv_obj_add_event_cb(dial.face, delete_dial, LV_EVENT_DELETE, &dial);
}

float suppress_zero(Dial &dial, float value, float enter, float release)
{
    if (!std::isfinite(value)) {
        dial.zero_latched = true;
        return value; // Preserve missing/error readings rather than showing zero.
    }
    const float threshold = dial.zero_latched ? release : enter;
    dial.zero_latched = std::fabs(value) <= threshold;
    return dial.zero_latched ? 0.0f : value;
}

void set_reading(Dial &dial, float value)
{
    if (!dial.reading)
        return;
    const bool was_valid = dial.valid;
    dial.valid = std::isfinite(value);
    dial.over_range = dial.valid && (value < 0.0f || value > dial.full_scale);
    lv_anim_delete(&dial, set_position);
    if (!dial.valid) {
        lv_label_set_text(dial.reading, "--.--");
        dial.position = 0;
    } else {
        lv_label_set_text_fmt(dial.reading, "%.2f", static_cast<double>(value));
        float ratio = value / dial.full_scale;
        if (ratio < 0.0f) ratio = 0.0f;
        if (ratio > 1.0f) ratio = 1.0f;
        const int32_t target = static_cast<int32_t>(ratio * 1000.0f);
        if (!was_valid) {
            dial.position = target;
        } else if (target != dial.position) {
            lv_anim_t anim;
            lv_anim_init(&anim);
            lv_anim_set_var(&anim, &dial);
            lv_anim_set_exec_cb(&anim, set_position);
            lv_anim_set_values(&anim, dial.position, target);
            lv_anim_set_duration(&anim, 180);
            lv_anim_set_path_cb(&anim, lv_anim_path_ease_out);
            lv_anim_start(&anim);
        }
    }
    lv_obj_set_style_text_color(dial.reading,
        lv_color_hex(dial.over_range ? kWarning : static_cast<uint32_t>(UI_TEXT)), 0);
    lv_obj_invalidate(dial.face);
}

void voltage_panel(lv_obj_t *root)
{
    lv_obj_t *card = panel(root, 8, 6, 228, 196);
    label_at(card, "VOLTAGE", &lv_font_montserrat_14, kVoltage, 12, 10, 100);
    lv_obj_t *range = label_at(card, "", &lv_font_montserrat_12,
                               UI_MUTED, 147, 11, 67);
    lv_label_set_text_fmt(range, "0-%.2f V", static_cast<double>(kVoltageFullScaleV));
    lv_obj_set_style_text_align(range, LV_TEXT_ALIGN_RIGHT, 0);
    const char *names[] = {"ADC1", "ADC2", "ADC3"};
    for (int i = 0; i < 3; ++i) {
        const int y = 32 + i * 53;
        Dial &dial = s_channels[i];
        create_dial(card, dial, 12, y, 48, kVoltage, kVoltageFullScaleV);
        label_at(card, names[i], &lv_font_montserrat_12, UI_MUTED, 77, y, 100);
        dial.reading = label_at(card, "--.--", &lv_font_montserrat_28,
                                 UI_TEXT, 75, y + 17, 109);
        dial.unit = label_at(card, "V", &lv_font_montserrat_14,
                              kVoltage, 194, y + 25, 20);
        if (i < 2)
            ui_surface(card, 77, y + 48, 137, 1, 0x2A363F);
    }
}

void current_panel(lv_obj_t *root)
{
    lv_obj_t *card = panel(root, 244, 6, 228, 118);
    label_at(card, "CURRENT", &lv_font_montserrat_14, kCurrent, 12, 10, 100);
    lv_obj_t *range = label_at(card, "", &lv_font_montserrat_12,
                               UI_MUTED, 112, 11, 102);
    lv_label_set_text_fmt(range, "0-%.3f mA", static_cast<double>(kCurrentFullScaleMa));
    lv_obj_set_style_text_align(range, LV_TEXT_ALIGN_RIGHT, 0);
    for (int i = 0; i < 2; ++i) {
        const int x = 9 + i * 110;
        Dial &dial = s_channels[4 + i];
        create_dial(card, dial, x + 14, 27, 64, kCurrent, kCurrentFullScaleMa);
        lv_obj_t *name = label_at(card, i == 0 ? "ADC5" : "ADC6",
            &lv_font_montserrat_12, UI_STATUS, x + 17, 77, 58);
        lv_obj_set_style_text_align(name, LV_TEXT_ALIGN_CENTER, 0);
        dial.reading = label_at(card, "--.--", &lv_font_montserrat_20,
                                 UI_TEXT, x, 93, 71);
        lv_obj_set_style_text_align(dial.reading, LV_TEXT_ALIGN_RIGHT, 0);
        dial.unit = label_at(card, "mA", &lv_font_montserrat_12,
                              kCurrent, x + 75, 100, 26);
    }
}

void frequency_voltage_panel(lv_obj_t *root)
{
    lv_obj_t *card = panel(root, 244, 132, 228, 70);
    create_dial(card, s_frequency, 8, 10, 48, kFrequency, kAdcPadFullScaleV);
    label_at(card, "LM331 FREQUENCY", &lv_font_montserrat_12,
             kFrequency, 68, 5, 145);
    s_frequency_hz = label_at(card, "----", &lv_font_montserrat_20,
                              UI_TEXT, 68, 20, 108);
    lv_obj_t *hz_unit = label_at(card, "Hz", &lv_font_montserrat_12,
                                 kFrequency, 181, 27, 31);
    lv_obj_set_style_text_align(hz_unit, LV_TEXT_ALIGN_RIGHT, 0);
    label_at(card, "VO", &lv_font_montserrat_12, UI_MUTED, 68, 51, 21);
    s_frequency.reading = label_at(card, "--.--", &lv_font_montserrat_12,
                                   UI_TEXT, 92, 51, 53);
    s_frequency.unit = label_at(card, "V", &lv_font_montserrat_12,
                                kFrequency, 147, 51, 15);
    lv_obj_t *range = label_at(card, "", &lv_font_montserrat_12,
                               UI_MUTED, 164, 51, 50);
    lv_label_set_text_fmt(range, "0-%.1fV", static_cast<double>(kAdcPadFullScaleV));
    lv_obj_set_style_text_align(range, LV_TEXT_ALIGN_RIGHT, 0);
}

float filter_frequency_voltage(float voltage)
{
    if (!std::isfinite(voltage)) {
        s_filtered_frequency_voltage = NAN;
        return NAN;
    }
    if (!std::isfinite(s_filtered_frequency_voltage)) {
        s_filtered_frequency_voltage = voltage;
    } else {
        s_filtered_frequency_voltage +=
            kLm331FilterAlpha * (voltage - s_filtered_frequency_voltage);
    }
    return s_filtered_frequency_voltage;
}

void set_status(const char *text, uint32_t color)
{
    if (!s_status) return;
    lv_label_set_text(s_status, text);
    lv_obj_set_style_text_color(s_status, lv_color_hex(color), 0);
}
} // namespace

void factory_adc_meter_page_update_channels(float adc1, float adc2, float adc3,
                                            float adc5, float adc6)
{
    const float values[] = {adc1, adc2, adc3, NAN, adc5, adc6};
    for (int i = 0; i < 6; ++i) {
        if (i == 3)
            continue;
        const float value = suppress_zero(s_channels[i], values[i],
            i < 3 ? kVoltageZeroEnterV : kCurrentZeroEnterMa,
            i < 3 ? kVoltageZeroReleaseV : kCurrentZeroReleaseMa);
        set_reading(s_channels[i], value);
    }
}

void factory_adc_meter_page_update_frequency(float voltage)
{
    const float filtered_voltage = filter_frequency_voltage(voltage);
    const float calibrated_voltage = suppress_zero(s_frequency,
        filtered_voltage - kLm331VoltageOffsetV,
        kLm331ZeroEnterV, kLm331ZeroReleaseV);
    set_reading(s_frequency, calibrated_voltage == 0.0f ? 0.0f : filtered_voltage);
    if (!s_frequency_hz)
        return;
    if (!std::isfinite(filtered_voltage)) {
        lv_label_set_text(s_frequency_hz, "----");
        lv_obj_set_style_text_color(s_frequency_hz, lv_color_hex(UI_MUTED), 0);
        return;
    }
    const float frequency = calibrated_voltage < 0.0f
                                ? NAN
                                : calibrated_voltage / kLm331VoltsPerHz *
                                      kLm331GainCorrection;
    if (!std::isfinite(frequency)) {
        lv_label_set_text(s_frequency_hz, "----");
        lv_obj_set_style_text_color(s_frequency_hz, lv_color_hex(kWarning), 0);
    } else {
        lv_label_set_text_fmt(s_frequency_hz, "%.1f", static_cast<double>(frequency));
        lv_obj_set_style_text_color(s_frequency_hz,
                                     lv_color_hex(frequency > (kAdcPadFullScaleV /
                                                               kLm331VoltsPerHz)
                                                       ? kWarning
                                                       : static_cast<uint32_t>(UI_TEXT)), 0);
    }
}

/* Legacy two-argument callers pass volts and milliamps, as before. */
void factory_adc_meter_page_update(float voltage, float current)
{
    factory_adc_meter_page_update_channels(voltage, voltage, voltage,
                                           current, current);
}

extern "C" void factory_adc_meter_page_create(Page *page)
{
    s_frequency_hz = nullptr;
    s_filtered_frequency_voltage = NAN;
    ui_style_page(page);
    voltage_panel(page->root);
    current_panel(page->root);
    frequency_voltage_panel(page->root);
    s_status = label_at(page->root, "WAITING", &lv_font_montserrat_12,
                         UI_MUTED, 12, 207, 190);
    lv_obj_t *sampling = label_at(page->root, "LM331 64 AVG + IIR",
        &lv_font_montserrat_12, UI_MUTED, 270, 207, 198);
    lv_obj_set_style_text_align(sampling, LV_TEXT_ALIGN_RIGHT, 0);
}

extern "C" void factory_adc_meter_page_timer(Page *)
{
    static bool initialized = false;
    auto &adc = bsp::get_adc();
    if (!initialized) {
        if (adc.init() != ESP_OK) {
            set_status("ADC INIT ERROR", kWarning);
            return;
        }
        initialized = true;
    }

    float voltages[] = {NAN, NAN, NAN};
    float currents[] = {NAN, NAN};
    float frequency_voltage = NAN;
    bool clipped = false;
    bool failed = false;
    const bsp::AdcInput inputs[] = {
        bsp::AdcInput::input1, bsp::AdcInput::input2, bsp::AdcInput::input3};
    for (int i = 0; i < 3; ++i) {
        bsp::AdcReading reading{};
        if (adc.read(inputs[i], reading, 16) == ESP_OK) {
            voltages[i] = reading.input_voltage_v;
            clipped |= reading.saturated;
        } else {
            failed = true;
        }
    }
    const bsp::AdcCurrentInput current_inputs[] = {
        bsp::AdcCurrentInput::input5, bsp::AdcCurrentInput::input6};
    for (int i = 0; i < 2; ++i) {
        bsp::AdcCurrentReading reading{};
        if (adc.read_current(current_inputs[i], reading, 16) == ESP_OK) {
            currents[i] = reading.current_ma;
            clipped |= reading.saturated;
        } else {
            failed = true;
        }
    }
    bsp::AdcFrequencyVoltageReading reading{};
    if (adc.read_frequency_voltage(reading, kLm331Samples) == ESP_OK) {
        frequency_voltage = reading.voltage_v;
        clipped |= reading.saturated;
    } else {
        failed = true;
    }
    factory_adc_meter_page_update_channels(voltages[0], voltages[1], voltages[2],
                                           currents[0], currents[1]);
    factory_adc_meter_page_update_frequency(frequency_voltage);
    if (failed)
        set_status("ADC READ ERROR", kWarning);
    else if (clipped)
        set_status("ADC CLIPPED", kWarning);
    else
        set_status("ADC ONLINE", UI_ACCENT);
}

extern "C" void factory_adc_meter_page_enter(Page *page)
{
    lv_obj_set_style_opa(page->root, LV_OPA_COVER, 0);
}
