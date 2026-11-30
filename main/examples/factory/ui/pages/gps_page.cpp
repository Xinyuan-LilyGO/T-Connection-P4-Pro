#include "common.h"

#include <device.hpp>
#include <esp_err.h>
#include <esp_log.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstring>

namespace
{
    // Configuration and persistent state.
    constexpr char kLogTag[] = "factory_gps";
    constexpr uint32_t kLogIntervalMs = 1000;
    constexpr uint32_t kCardColor = 0x202B32;
    constexpr uint32_t kWarningColor = 0xF6C85F;
    constexpr uint32_t kErrorColor = 0xFF8A80;

    struct GpsPageData
    {
        lv_obj_t *views[3];
        lv_obj_t *tabs[3];
        unsigned view;
        lv_obj_t *state;
        lv_obj_t *satellites;
        lv_obj_t *satellite_detail;
        lv_obj_t *stream;
        lv_obj_t *signal_bars[4];
        lv_obj_t *latitude;
        lv_obj_t *longitude;
        lv_obj_t *altitude;
        lv_obj_t *speed;
        lv_obj_t *course;
        lv_obj_t *hdop;
        lv_obj_t *utc;
        bsp::GpsData snapshot;
        bool initialized;
        bool log_pending;
        uint32_t last_log_ms;
        uint32_t last_log_sequence;
        uint32_t last_published_records;
        uint32_t last_record_ms;
    };

    GpsPageData page_data{};

    constexpr bsp::GpsConfig kGpsConfig{9600, 9600};
    TaskHandle_t gps_task_handle{};
    SemaphoreHandle_t gps_mutex{};
    bsp::GpsData gps_data{};
    bsp::GpsDiagnostics gps_diagnostic_data{};
    std::atomic<bool> has_fix{};
    std::atomic<esp_err_t> gps_error{ESP_ERR_NOT_FINISHED};
    bool gps_initialized{};

    // GPS data layer: fix freshness and background acquisition.
    // A BSP read can publish several sentences, with GSV as the final sentence.
    // Track changed position records too, rather than checking last_sentence alone.
    class GpsFixTracker
    {
        static constexpr int64_t fresh_us = 5000000;
        struct Record
        {
            bool received{}, valid{};
            pdl::gps::UtcTime utc{};
            int64_t updated_us{};
        } records_[3];
        bool latest_valid_{};
        int64_t latest_us_{};

        template <typename PositionRecord>
        void observe_record(unsigned index, const PositionRecord &record,
                            bool last_sentence, int64_t now)
        {
            auto &previous = records_[index];
            const auto &a = previous.utc;
            const auto &b = record.utc;
            const bool changed = previous.received != record.received ||
                previous.valid != record.valid || a.valid != b.valid ||
                a.hour != b.hour || a.minute != b.minute || a.second != b.second ||
                a.millisecond != b.millisecond;
            if (record.received && (changed || last_sentence))
            {
                previous = {record.received, record.valid, record.utc, now};
                latest_valid_ = record.valid;
                latest_us_ = now;
            }
        }

    public:
        void observe(const pdl::gps::L76kData &data, int64_t now)
        {
            using pdl::gps::Sentence;
            observe_record(0, data.rmc, false, now);
            observe_record(1, data.gga, false, now);
            observe_record(2, data.gll, false, now);
            // The final position sentence, if present, takes precedence.
            if (data.last_sentence == Sentence::rmc)
                observe_record(0, data.rmc, true, now);
            else if (data.last_sentence == Sentence::gga)
                observe_record(1, data.gga, true, now);
            else if (data.last_sentence == Sentence::gll)
                observe_record(2, data.gll, true, now);
        }

        void invalidate() { latest_valid_ = false; }

        bool fixed(int64_t now) const
        {
            return latest_valid_ && now - latest_us_ < fresh_us;
        }

        void apply(pdl::gps::L76kData &data, int64_t now) const
        {
            const bool current = fixed(now);
            data.rmc.valid &= current && now - records_[0].updated_us < fresh_us;
            data.gga.valid &= current && now - records_[1].updated_us < fresh_us;
            data.gll.valid &= current && now - records_[2].updated_us < fresh_us;
            if (!current)
                for (auto &gsa : data.gsa)
                    gsa.fix_type = 1;
        }
    };

    void gps_task(void *)
    {
        // Only this worker touches the UART/parser; pages read a mutex-protected copy.
        static bsp::GpsData reading{};
        static bsp::GpsDiagnostics diagnostics{};
        bool initialized = false;
        GpsFixTracker fix;
        while (true)
        {
            if (!initialized)
            {
                const auto error = bsp::get_l76k().init(kGpsConfig);
                initialized = error == ESP_OK;
                gps_error = error;
                xSemaphoreTake(gps_mutex, portMAX_DELAY);
                gps_initialized = initialized;
                xSemaphoreGive(gps_mutex);
                if (!initialized)
                {
                    ESP_LOGW(kLogTag, "GPS init: %s", esp_err_to_name(error));
                    vTaskDelay(pdMS_TO_TICKS(5000));
                    continue;
                }
            }

            const auto error = bsp::get_l76k().read(reading, 100);
            gps_error = error;
            const int64_t now = esp_timer_get_time();
            if (error == ESP_OK)
            {
                fix.observe(reading, now);
            }
            else if (error != ESP_ERR_TIMEOUT)
            {
                fix.invalidate();
            }
            xSemaphoreTake(gps_mutex, portMAX_DELAY);
            gps_data = reading;
            fix.apply(gps_data, now);
            has_fix = fix.fixed(now);
            xSemaphoreGive(gps_mutex);
            if (bsp::get_l76k().get_diagnostics(diagnostics) == ESP_OK)
            {
                xSemaphoreTake(gps_mutex, portMAX_DELAY);
                gps_diagnostic_data = diagnostics;
                xSemaphoreGive(gps_mutex);
            }
            vTaskDelay(pdMS_TO_TICKS(10));
        }
    }

    // Data selection, signal strength and text formatting.
    bool finite(double value)
    {
        return std::isfinite(value);
    }

    const pdl::gps::Position *current_position(const bsp::GpsData &data)
    {
        if (data.rmc.valid)
            return &data.rmc.position;
        if (data.gga.valid)
            return &data.gga.position;
        if (data.gll.valid)
            return &data.gll.position;
        return nullptr;
    }

    pdl::gps::UtcTime current_utc(const bsp::GpsData &data)
    {
        if (data.rmc.utc.valid)
            return data.rmc.utc;
        if (data.gga.utc.valid)
            return data.gga.utc;
        if (data.gll.utc.valid)
            return data.gll.utc;
        return {};
    }

    int fix_type(const bsp::GpsData &data)
    {
        int type = 0;
        for (const auto &gsa : data.gsa)
            if (gsa.received && gsa.fix_type > type)
                type = gsa.fix_type;
        if (data.gga.valid && type < 2)
            type = data.gga.quality >= 2 ? 3 : 2;
        if (data.rmc.valid && type < 2)
            type = 2;
        return type;
    }

    unsigned signal_level(const bsp::GpsData &data)
    {
        // Use the mean C/N0 of up to four strongest tracked satellites.
        // Reception strength is independent of whether a position fix exists.
        double strongest[4]{};
        unsigned count = 0;
        for (const auto &gsv : data.gsv)
        {
            if (!gsv.received)
                continue;
            for (unsigned i = 0; i < gsv.satellite_count && i < gsv.satellites.size(); ++i)
            {
                const auto &satellite = gsv.satellites[i];
                if (!satellite.id || !finite(satellite.cn0_db_hz) || satellite.cn0_db_hz <= 0)
                    continue;
                if (count < 4)
                    ++count;
                double value = satellite.cn0_db_hz;
                for (auto &best : strongest)
                    if (value > best)
                    {
                        const double previous = best;
                        best = value;
                        value = previous;
                    }
            }
        }
        if (!count)
            return 0;
        double total = 0;
        for (const auto value : strongest)
            total += value;
        const double average = total / count;
        return average >= 45 ? 4 : average >= 35 ? 3 : average >= 25 ? 2 : 1;
    }

    void format_number(char *buffer, std::size_t size, double value,
                       const char *format)
    {
        if (finite(value))
            std::snprintf(buffer, size, format, value);
        else
            std::snprintf(buffer, size, "--");
    }

    void format_coordinate(char *buffer, std::size_t size, double value,
                           char positive_hemisphere, char negative_hemisphere)
    {
        if (finite(value))
            std::snprintf(buffer, size, "%.7f° %c", std::fabs(value),
                          value < 0 ? negative_hemisphere : positive_hemisphere);
        else
            std::snprintf(buffer, size, "--");
    }

    void format_utc(char *buffer, std::size_t size, const pdl::gps::UtcTime &utc)
    {
        if (!utc.valid)
            std::snprintf(buffer, size, "--:--:--Z");
        else
            std::snprintf(buffer, size, "%02u:%02u:%02uZ", unsigned(utc.hour),
                          unsigned(utc.minute), unsigned(utc.second));
    }

    // Receiver diagnostics.
    void log_gps(esp_err_t error)
    {
        if (!page_data.log_pending && lv_tick_elaps(page_data.last_log_ms) < kLogIntervalMs)
            return;
        page_data.log_pending = false;
        page_data.last_log_ms = lv_tick_get();

        if (!page_data.initialized)
        {
            ESP_LOGE(kLogTag, "GPS init failed: %s", esp_err_to_name(error));
            return;
        }

        const auto &data = page_data.snapshot;
        ESP_LOGI(kLogTag, "GPS read=%s sequence=%lu new_records=%lu (latest per sentence, UTC)",
                 esp_err_to_name(error), static_cast<unsigned long>(data.sequence),
                 static_cast<unsigned long>(data.sequence - page_data.last_log_sequence));
        page_data.last_log_sequence = data.sequence;

        const auto &r = data.rmc;
        ESP_LOGI(kLogTag, "RMC received=%d fix=%d date_valid=%d time_valid=%d UTC=%04u-%02u-%02u %02u:%02u:%02u lat=%.7f lon=%.7f speed=%.2f km/h course=%.2f deg",
                 r.received, r.valid, r.date.valid, r.utc.valid,
                 unsigned(r.date.year), unsigned(r.date.month), unsigned(r.date.day),
                 unsigned(r.utc.hour), unsigned(r.utc.minute), unsigned(r.utc.second),
                 r.position.latitude_deg, r.position.longitude_deg, r.speed_kmh, r.course_deg);

        const auto &g = data.gga;
        ESP_LOGI(kLogTag, "GGA received=%d fix=%d quality=%u used=%u view(GP/GL/BD)=%u/%u/%u lat=%.7f lon=%.7f altitude=%.2f m HDOP=%.2f",
                 g.received, g.valid, unsigned(g.quality), unsigned(g.satellites_used),
                 unsigned(data.gsv[0].satellites_visible), unsigned(data.gsv[1].satellites_visible),
                 unsigned(data.gsv[2].satellites_visible),
                 g.position.latitude_deg, g.position.longitude_deg, g.altitude_m, g.hdop);

        // Diagnostics remain available on timeout. Keep this sizeable snapshot
        // off the UI task stack, and serialize access with the reads above.
        static bsp::GpsDiagnostics diagnostics;
        const esp_err_t diagnostic_error = factory_status::gps_diagnostics(diagnostics);
        if (diagnostic_error != ESP_OK)
        {
            ESP_LOGW(kLogTag, "GPS diagnostics failed: %s", esp_err_to_name(diagnostic_error));
            return;
        }
        const auto &s = diagnostics.statistics;
        ESP_LOGI(kLogTag, "RX baud=%lu bytes=%lu frames=%lu checksum_ok=%lu published=%lu bad_checksum=%lu malformed=%lu unsupported=%lu overflow=%lu",
                 static_cast<unsigned long>(diagnostics.host_baudrate),
                 static_cast<unsigned long>(s.received_bytes), static_cast<unsigned long>(s.framed_sentences),
                 static_cast<unsigned long>(s.checksum_valid_sentences), static_cast<unsigned long>(s.published_records),
                 static_cast<unsigned long>(s.checksum_errors), static_cast<unsigned long>(s.malformed_sentences),
                 static_cast<unsigned long>(s.unsupported_sentences), static_cast<unsigned long>(s.overflows));

        if (!s.published_records)
        {
            ESP_LOGI(kLogTag, "RX pad=%d WUP=%d (instantaneous pin levels)",
                     diagnostics.rx_level, diagnostics.wakeup_level);
            if (s.last_rx_size)
            {
                // The retained chunk may start partway through a sentence.
                // Print both ASCII and hex so baud/format problems remain visible.
                char raw_text[33]{};
                char raw_hex[97]{};
                const unsigned count = s.last_rx_size < s.last_rx.size()
                                           ? s.last_rx_size : s.last_rx.size();
                for (unsigned i = 0; i < count; ++i)
                {
                    const auto byte = s.last_rx[i];
                    raw_text[i] = byte >= 0x20 && byte <= 0x7e ? static_cast<char>(byte) : '.';
                    std::snprintf(raw_hex + i * 3, sizeof(raw_hex) - i * 3, "%02X ", unsigned(byte));
                }
                ESP_LOGI(kLogTag, "Last RX chunk prefix (%u bytes, nonprintable='.'): %s", count, raw_text);
                ESP_LOGI(kLogTag, "Last RX hex: %s", raw_hex);
            }
            if (!s.received_bytes)
                ESP_LOGW(kLogTag, "No UART bytes: check module power/wakeup and RX wiring");
            else if (!s.framed_sentences)
                ESP_LOGW(kLogTag, "UART bytes but no complete $...LF frame: verify actual module baudrate and NMEA output; host baud alone does not configure the module");
            else if (!s.checksum_valid_sentences)
                ESP_LOGW(kLogTag, "No checksum-valid NMEA: inspect raw bytes, baudrate and signal integrity");
            if (s.last_malformed[0])
                ESP_LOGW(kLogTag, "Last malformed NMEA (retained): %s", s.last_malformed.data());
            if (s.last_unsupported[0])
                ESP_LOGI(kLogTag, "Last unsupported NMEA (retained): %s", s.last_unsupported.data());
        }
    }

    // Reusable widget helpers.
    lv_obj_t *card(lv_obj_t *root, int x, int y, int width, int height)
    {
        lv_obj_t *obj = ui_surface(root, x, y, width, height, kCardColor);
        lv_obj_set_style_radius(obj, 10, 0);
        lv_obj_set_style_border_width(obj, 1, 0);
        lv_obj_set_style_border_color(obj, lv_color_hex(UI_BORDER), 0);
        return obj;
    }

    lv_obj_t *caption(lv_obj_t *parent, const char *text, int x, int y,
                      uint32_t color = UI_MUTED)
    {
        lv_obj_t *label = ui_label(parent, text, &lv_font_montserrat_12, color);
        lv_obj_set_pos(label, x, y);
        lv_obj_set_style_text_letter_space(label, 1, 0);
        return label;
    }

    lv_obj_t *reading(lv_obj_t *parent, const char *text, int x, int y,
                      int width, uint32_t color = UI_TEXT)
    {
        lv_obj_t *label = ui_label(parent, text, &lv_font_montserrat_14, color);
        lv_obj_set_width(label, width);
        lv_label_set_long_mode(label, LV_LABEL_LONG_CLIP);
        lv_obj_set_pos(label, x, y);
        return label;
    }

    void set_text(lv_obj_t *label, const char *text)
    {
        if (label != nullptr)
            lv_label_set_text(label, text);
    }

    void metric(lv_obj_t *panel, const char *label, lv_obj_t **value, int x, int y)
    {
        caption(panel, label, x, y);
        *value = reading(panel, "--", x, y + 16, 132);
    }

    lv_obj_t *button(lv_obj_t *parent, const char *text, int x, int y, int width, int height)
    {
        auto *obj = ui_surface(parent, x, y, width, height, UI_SURFACE);
        lv_obj_add_flag(obj, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_style_radius(obj, 6, 0);
        lv_obj_set_style_bg_color(obj, lv_color_hex(UI_PRESSED), LV_STATE_PRESSED);
        lv_obj_set_style_bg_color(obj, lv_color_hex(UI_PRESSED), LV_STATE_CHECKED);
        lv_obj_set_style_text_color(obj, lv_color_hex(UI_ACCENT), LV_STATE_CHECKED);
        lv_obj_set_style_opa(obj, LV_OPA_40, LV_STATE_DISABLED);
        auto *label = ui_label(obj, text, &lv_font_montserrat_14, UI_MUTED);
        // Inherit text color so checked and pressed states affect the label.
        lv_obj_remove_local_style_prop(label, LV_STYLE_TEXT_COLOR, 0);
        lv_obj_set_style_text_color(obj, lv_color_hex(UI_MUTED), 0);
        lv_obj_center(label);
        return obj;
    }

    namespace gps_visuals
    {
        constexpr unsigned kPerPage = 8;
        constexpr uint32_t kColors[] = {UI_ACCENT, 0x79C8F2, 0xF6C85F};
        constexpr const char *kNames[] = {"GPS", "GLONASS", "BEIDOU"};
        constexpr char kPrefixes[] = {'G', 'R', 'B'};
        struct SatelliteRef
        {
            unsigned system;
            const pdl::gps::Satellite *satellite;
        };
        struct PlotPoint { int x, y; bool valid; };
        struct State
        {
            const bsp::GpsData *data;
            lv_obj_t *sky;
            lv_obj_t *signals;
            lv_obj_t *previous;
            lv_obj_t *next;
            lv_obj_t *page_label;
            SatelliteRef satellites[96];
            lv_area_t labels[96];
            PlotPoint points[96];
            unsigned count;
            unsigned page;
            unsigned label_count;
            bool live;
        };
        State state{};

        // Satellite data helpers.
        bool used(const SatelliteRef &ref)
        {
            const auto &gsa = state.data->gsa[ref.system];
            if (!state.live || !gsa.received || gsa.fix_type < 2 ||
                !(state.data->rmc.valid || state.data->gga.valid || state.data->gll.valid))
                return false;
            for (const auto id : gsa.satellite_ids)
                if (id && id == ref.satellite->id)
                    return true;
            return false;
        }

        bool has_signal(const pdl::gps::Satellite &sat)
        {
            return std::isfinite(sat.cn0_db_hz) && sat.cn0_db_hz > 0;
        }

        void satellite_name(char *buffer, std::size_t size, const SatelliteRef &ref)
        {
            std::snprintf(buffer, size, "%c%02u", kPrefixes[ref.system], unsigned(ref.satellite->id));
        }

        unsigned pages() { return std::max(1U, (state.count + kPerPage - 1) / kPerPage); }

        // Drawing primitives: no widget per satellite or grid line.
        void text(lv_layer_t *layer, const lv_area_t &box, const char *value,
                  uint32_t color = UI_TEXT, const lv_font_t *font = &lv_font_montserrat_12,
                  lv_text_align_t align = LV_TEXT_ALIGN_LEFT)
        {
            lv_draw_label_dsc_t dsc;
            lv_draw_label_dsc_init(&dsc);
            dsc.text = value;
            dsc.text_local = 1; // Draw tasks outlive formatted strings on the stack.
            dsc.font = font;
            dsc.color = lv_color_hex(color);
            dsc.align = align;
            lv_draw_label(layer, &dsc, &box);
        }

        void line(lv_layer_t *layer, int x1, int y1, int x2, int y2,
                  uint32_t color = UI_BORDER)
        {
            lv_draw_line_dsc_t dsc;
            lv_draw_line_dsc_init(&dsc);
            dsc.p1 = {static_cast<lv_value_precise_t>(x1), static_cast<lv_value_precise_t>(y1)};
            dsc.p2 = {static_cast<lv_value_precise_t>(x2), static_cast<lv_value_precise_t>(y2)};
            dsc.color = lv_color_hex(color);
            dsc.width = 1;
            lv_draw_line(layer, &dsc);
        }

        void rectangle(lv_layer_t *layer, const lv_area_t &box, uint32_t color,
                       bool outline = false, int radius = 0)
        {
            lv_draw_rect_dsc_t dsc;
            lv_draw_rect_dsc_init(&dsc);
            dsc.radius = radius;
            dsc.bg_color = lv_color_hex(color);
            dsc.bg_opa = outline ? LV_OPA_TRANSP : LV_OPA_COVER;
            dsc.border_color = lv_color_hex(color);
            dsc.border_width = outline ? 1 : 0;
            lv_draw_rect(layer, &dsc, &box);
        }

        // Sky and signal drawing callbacks.
        void draw_sky(lv_event_t *event)
        {
            lv_area_t panel;
            lv_obj_get_coords(lv_event_get_target_obj(event), &panel);
            auto *layer = lv_event_get_layer(event);
            const int x = panel.x1, y = panel.y1;
            const int cx = x + 104, cy = y + 86, radius = 65;
            for (unsigned ring = 1; ring <= 3; ++ring)
            {
                lv_draw_arc_dsc_t arc;
                lv_draw_arc_dsc_init(&arc);
                arc.center = {cx, cy};
                arc.radius = radius * ring / 3;
                arc.width = 1;
                arc.start_angle = 0;
                arc.end_angle = 360;
                arc.color = lv_color_hex(UI_BORDER);
                lv_draw_arc(layer, &arc);
            }
            line(layer, cx - radius, cy, cx + radius, cy);
            line(layer, cx, cy - radius, cx, cy + radius);
            text(layer, {cx - 8, y + 2, cx + 8, y + 16}, "N", UI_ACCENT, &lv_font_montserrat_12, LV_TEXT_ALIGN_CENTER);
            text(layer, {cx - 8, y + 159, cx + 8, y + 172}, "S", UI_MUTED, &lv_font_montserrat_12, LV_TEXT_ALIGN_CENTER);
            text(layer, {x + 17, cy - 6, x + 33, cy + 9}, "W", UI_MUTED);
            text(layer, {x + 177, cy - 6, x + 193, cy + 9}, "E", UI_MUTED);
            text(layer, {x + 217, y + 11, x + 445, y + 28}, "SATELLITE SKY", UI_ACCENT, &lv_font_montserrat_14);
            char value[48];
            unsigned visible[3]{};
            if (state.live)
                for (unsigned i = 0; i < 3; ++i)
                    if (state.data->gsv[i].received)
                        visible[i] = state.data->gsv[i].satellites_visible;
            const unsigned used_count = state.live && state.data->gga.received ? state.data->gga.satellites_used : 0;
            std::snprintf(value, sizeof(value), "%02u USED / %02u IN VIEW", used_count, visible[0] + visible[1] + visible[2]);
            text(layer, {x + 217, y + 37, x + 450, y + 53}, value);
            for (unsigned i = 0; i < 3; ++i)
            {
                const int row = y + 61 + i * 22;
                rectangle(layer, {x + 218, row + 3, x + 224, row + 9}, kColors[i], false, 3);
                text(layer, {x + 234, row, x + 350, row + 15}, kNames[i], UI_STATUS);
                std::snprintf(value, sizeof(value), "%02u", visible[i]);
                text(layer, {x + 409, row, x + 445, row + 15}, value, UI_TEXT, &lv_font_montserrat_12, LV_TEXT_ALIGN_RIGHT);
            }
            text(layer, {x + 217, y + 134, x + 449, y + 149}, "RING = USED IN FIX", UI_MUTED);
            const char *hint = !state.live ? "WAITING FOR SATELLITES" : state.count ? "CENTER = OVERHEAD" : "NO SATELLITES IN VIEW";
            text(layer, {x + 217, y + 154, x + 453, y + 169}, hint, UI_MUTED);

            state.label_count = 0;
            for (unsigned i = 0; i < state.count; ++i)
            {
                const auto &ref = state.satellites[i];
                const auto &sat = *ref.satellite;
                state.points[i].valid = false;
                if (!std::isfinite(sat.azimuth_deg) || !std::isfinite(sat.elevation_deg) ||
                    sat.azimuth_deg < 0 || sat.azimuth_deg >= 360 || sat.elevation_deg < 0 || sat.elevation_deg > 90)
                    continue;
                const double angle = sat.azimuth_deg * 3.141592653589793 / 180;
                const double distance = radius * (90 - sat.elevation_deg) / 90;
                const int sx = cx + std::lround(distance * std::sin(angle));
                const int sy = cy - std::lround(distance * std::cos(angle));
                state.points[i] = {sx, sy, true};
                const uint32_t color = has_signal(sat) ? kColors[ref.system] : uint32_t(UI_MUTED);
                rectangle(layer, {sx - 3, sy - 3, sx + 3, sy + 3}, color, !has_signal(sat), 4);
                if (used(ref))
                    rectangle(layer, {sx - 6, sy - 6, sx + 6, sy + 6}, color, true, 7);
            }
        // Satellites can share a bearing. Suppress colliding labels, never markers.
            for (unsigned i = 0; i < state.count; ++i)
            {
                const auto &ref = state.satellites[i];
                const auto &point = state.points[i];
                if (!point.valid) continue;
                const int sx = point.x, sy = point.y;
                satellite_name(value, sizeof(value), ref);
                const int width = lv_text_get_width(value, std::strlen(value), &lv_font_montserrat_12, 0);
                const lv_point_t candidates[] = {{sx + 9, sy - 6}, {sx - width - 9, sy - 6},
                                                 {sx - width / 2, sy + 9}, {sx - width / 2, sy - 23}};
                for (const auto &candidate : candidates)
                {
                    lv_area_t box{candidate.x, candidate.y, candidate.x + width - 1, candidate.y + 13};
                    if (box.x1 < x + 35 || box.x2 > x + 174 || box.y1 < y + 20 || box.y2 > y + 151)
                        continue;
                    bool overlaps = false;
                    for (unsigned j = 0; j < state.label_count; ++j)
                    {
                        const auto &other = state.labels[j];
                        if (box.x1 <= other.x2 + 2 && box.x2 + 2 >= other.x1 &&
                            box.y1 <= other.y2 + 2 && box.y2 + 2 >= other.y1)
                            overlaps = true;
                    }
                    for (unsigned j = 0; j < state.count; ++j)
                    {
                        const auto &other = state.points[j];
                        if (other.valid && box.x1 <= other.x + 7 && box.x2 >= other.x - 7 &&
                            box.y1 <= other.y + 7 && box.y2 >= other.y - 7)
                            overlaps = true;
                    }
                    if (!overlaps)
                    {
                        state.labels[state.label_count++] = box;
                        text(layer, box, value, kColors[ref.system]);
                        break;
                    }
                }
            }
        }

        void draw_signals(lv_event_t *event)
        {
            lv_area_t panel;
            lv_obj_get_coords(lv_event_get_target_obj(event), &panel);
            auto *layer = lv_event_get_layer(event);
            const int x = panel.x1, y = panel.y1;
            text(layer, {x + 13, y + 9, x + 205, y + 25}, "SIGNAL  C/N0", UI_ACCENT, &lv_font_montserrat_14);
            text(layer, {x + 210, y + 12, x + 285, y + 27}, "dB-Hz", UI_MUTED);
            constexpr int bottom = 133, height = 84;
            char value[24];
            for (int db = 0; db <= 60; db += 20)
            {
                const int row = y + bottom - db * height / 60;
                line(layer, x + 38, row, x + 447, row);
                std::snprintf(value, sizeof(value), "%d", db);
                text(layer, {x + 9, row - 6, x + 31, row + 8}, value, UI_MUTED, &lv_font_montserrat_12, LV_TEXT_ALIGN_RIGHT);
            }
            if (!state.count)
            {
                text(layer, {x + 80, y + 80, x + 420, y + 100}, state.live ? "NO SATELLITES IN VIEW" : "WAITING FOR SATELLITES",
                     UI_MUTED, &lv_font_montserrat_14, LV_TEXT_ALIGN_CENTER);
                return;
            }
            const unsigned begin = state.page * kPerPage;
            for (unsigned slot = 0; slot < kPerPage && begin + slot < state.count; ++slot)
            {
                const auto &ref = state.satellites[begin + slot];
                const auto &sat = *ref.satellite;
                const int left = x + 48 + slot * 50;
                const bool valid = has_signal(sat);
                const int bar_height = valid ? std::max(1L, std::lround(std::clamp(sat.cn0_db_hz, 0.0, 60.0) * height / 60)) : 0;
                if (valid)
                    rectangle(layer, {left, y + bottom - bar_height, left + 25, y + bottom - 1}, kColors[ref.system]);
                else
                    rectangle(layer, {left, y + bottom - 2, left + 25, y + bottom - 1}, UI_BORDER);
                if (valid) std::snprintf(value, sizeof(value), "%.0f", sat.cn0_db_hz);
                else std::snprintf(value, sizeof(value), "--");
                const int value_y = y + bottom - bar_height - 17;
                text(layer, {left - 8, value_y, left + 33, value_y + 14}, value, UI_TEXT, &lv_font_montserrat_12, LV_TEXT_ALIGN_CENTER);
                satellite_name(value, sizeof(value), ref);
                text(layer, {left - 8, y + 140, left + 33, y + 154}, value, kColors[ref.system], &lv_font_montserrat_12, LV_TEXT_ALIGN_CENTER);
            }
            text(layer, {x + 46, y + 158, x + 177, y + 172}, "G:GPS", kColors[0]);
            text(layer, {x + 171, y + 158, x + 305, y + 172}, "R:GLONASS", kColors[1]);
            text(layer, {x + 329, y + 158, x + 453, y + 172}, "B:BEIDOU", kColors[2]);
        }

        // Paging events and satellite view refresh.
        void update_paging()
        {
            state.page = std::min(state.page, pages() - 1);
            lv_label_set_text_fmt(state.page_label, "%u / %u", state.page + 1, pages());
            if (state.page) lv_obj_remove_state(state.previous, LV_STATE_DISABLED);
            else lv_obj_add_state(state.previous, LV_STATE_DISABLED);
            if (state.page + 1 < pages()) lv_obj_remove_state(state.next, LV_STATE_DISABLED);
            else lv_obj_add_state(state.next, LV_STATE_DISABLED);
        }

        void paging_event(lv_event_t *event)
        {
            const bool forward = lv_event_get_user_data(event) != nullptr;
            if (forward && state.page + 1 < pages()) ++state.page;
            else if (!forward && state.page) --state.page;
            update_paging();
            lv_obj_invalidate(state.signals);
        }

        void update(const bsp::GpsData &data, bool live)
        {
            state.data = &data;
            state.live = live;
            state.count = 0;
            if (live)
                for (unsigned system = 0; system < 3; ++system)
                {
                    const auto &group = data.gsv[system];
                    if (!group.received) continue;
                    for (unsigned i = 0; i < group.satellite_count && i < group.satellites.size(); ++i)
                    {
                        const auto &satellite = group.satellites[i];
                        if (!satellite.id) continue;
                        state.satellites[state.count++] = {system, &satellite};
                    }
                }
        // Keep columns stable as reception changes; star strength is not a sort key.
            std::sort(state.satellites, state.satellites + state.count, [](const SatelliteRef &a, const SatelliteRef &b) {
                return a.system != b.system ? a.system < b.system : a.satellite->id < b.satellite->id;
            });
            update_paging();
            lv_obj_invalidate(state.sky);
            lv_obj_invalidate(state.signals);
        }
    } // namespace gps_visuals

    // Page refresh: apply the receiver snapshot to widgets and plots.
    void update_state(const bsp::GpsData &data, bool initialized)
    {
        const int type = fix_type(data);
        const char *state = "WAITING";
        uint32_t color = UI_MUTED;
        if (!initialized)
        {
            state = "INIT ERROR";
            color = kErrorColor;
        }
        else if (type >= 3)
        {
            state = "3D FIX";
            color = UI_ACCENT;
        }
        else if (type == 2)
        {
            state = "2D FIX";
            color = kWarningColor;
        }
        else if (data.rmc.received || data.gga.received || data.gll.received)
        {
            state = "SEARCHING";
            color = kWarningColor;
        }

        set_text(page_data.state, state);
        lv_obj_set_style_text_color(page_data.state, lv_color_hex(color), 0);
    }

    void update_snapshot(const bsp::GpsData &data)
    {
        char text[40];
        const auto *position = current_position(data);
        format_coordinate(text, sizeof(text), position ? position->latitude_deg : NAN, 'N', 'S');
        set_text(page_data.latitude, text);
        format_coordinate(text, sizeof(text), position ? position->longitude_deg : NAN, 'E', 'W');
        set_text(page_data.longitude, text);

        const unsigned used = data.gga.received ? unsigned(data.gga.satellites_used) : 0;
        unsigned visible = 0;
        for (const auto &gsv : data.gsv)
            if (gsv.received)
                visible += gsv.satellites_visible;
        std::snprintf(text, sizeof(text), "%02u", used);
        set_text(page_data.satellites, text);
        std::snprintf(text, sizeof(text), "IN VIEW  %02u", visible);
        set_text(page_data.satellite_detail, text);

        format_number(text, sizeof(text), data.gga.altitude_m, "%.1f m");
        set_text(page_data.altitude, text);
        const double speed = finite(data.rmc.speed_kmh) ? data.rmc.speed_kmh : data.vtg.speed_kmh;
        format_number(text, sizeof(text), speed, "%.1f km/h");
        set_text(page_data.speed, text);
        const double course = finite(data.rmc.course_deg) ? data.rmc.course_deg : data.vtg.course_deg;
        format_number(text, sizeof(text), course, "%.1f°");
        set_text(page_data.course, text);
        const double hdop = finite(data.gga.hdop) ? data.gga.hdop : data.gsa[0].hdop;
        format_number(text, sizeof(text), hdop, "%.2f");
        set_text(page_data.hdop, text);

        format_utc(text, sizeof(text), current_utc(data));
        set_text(page_data.utc, text);
    }

    void update_receiver()
    {
        static bsp::GpsDiagnostics diagnostics;
        unsigned level = 0;
        bool live = false;
        if (page_data.initialized && factory_status::gps_diagnostics(diagnostics) == ESP_OK)
        {
            if (diagnostics.host_baudrate)
                lv_label_set_text_fmt(page_data.stream, "%lu bps",
                                      static_cast<unsigned long>(diagnostics.host_baudrate));
            else
                set_text(page_data.stream, "-- bps");

            const auto records = diagnostics.statistics.published_records;
            if (records != page_data.last_published_records)
            {
                page_data.last_published_records = records;
                page_data.last_record_ms = lv_tick_get();
            }
            if (records && lv_tick_elaps(page_data.last_record_ms) < 5000)
            {
                live = true;
                level = signal_level(page_data.snapshot);
            }
        }
        else
            set_text(page_data.stream, "-- bps");

        for (unsigned i = 0; i < 4; ++i)
            lv_obj_set_style_bg_color(page_data.signal_bars[i],
                                      lv_color_hex(i < level ? UI_ACCENT : UI_BORDER), 0);
        gps_visuals::update(page_data.snapshot, live);
    }

    // Tab interaction.
    void show_view(unsigned view, bool animate = true)
    {
        if (view >= 3) return;
        page_data.view = view;
        for (unsigned i = 0; i < 3; ++i)
        {
            lv_anim_delete(page_data.views[i], ui_set_opacity);
            if (i == view)
            {
                lv_obj_remove_flag(page_data.views[i], LV_OBJ_FLAG_HIDDEN);
                lv_obj_add_state(page_data.tabs[i], LV_STATE_CHECKED);
                if (animate) ui_animate_opacity(page_data.views[i], 0, LV_OPA_COVER, 140, 0);
                else lv_obj_set_style_opa(page_data.views[i], LV_OPA_COVER, 0);
            }
            else
            {
                lv_obj_add_flag(page_data.views[i], LV_OBJ_FLAG_HIDDEN);
                lv_obj_remove_state(page_data.tabs[i], LV_STATE_CHECKED);
            }
        }
    }

    void tab_event(lv_event_t *event)
    {
        show_view(static_cast<unsigned>(reinterpret_cast<uintptr_t>(lv_event_get_user_data(event))));
    }

    // Page construction: cards first, then composed views.
    void build_status_card(lv_obj_t *root)
    {
        lv_obj_t *panel = card(root, 8, 8, 156, 174);
        lv_obj_t *mark = ui_surface(panel, 14, 11, 8, 8, UI_ACCENT);
        lv_obj_set_style_radius(mark, LV_RADIUS_CIRCLE, 0);
        caption(panel, "GPS  /  L76K", 30, 8, UI_TEXT);
        page_data.state = ui_label(panel, "WAITING", &lv_font_montserrat_16, UI_MUTED);
        lv_obj_set_pos(page_data.state, 14, 27);

        page_data.satellites = ui_label(panel, "00", &lv_font_montserrat_48, UI_TEXT);
        lv_obj_set_pos(page_data.satellites, 12, 46);
        // Four equal-width rectangles share a baseline and rise left to right.
        for (unsigned i = 0; i < 4; ++i)
        {
            const int height = 8 + static_cast<int>(i) * 8;
            page_data.signal_bars[i] = ui_surface(panel, 94 + static_cast<int>(i) * 12,
                                                  90 - height, 8, height, UI_BORDER);
        }
        caption(panel, "SATELLITES USED", 14, 98, UI_MUTED);
        page_data.satellite_detail = ui_label(panel, "IN VIEW  00",
                                              &lv_font_montserrat_12, UI_STATUS);
        lv_obj_set_pos(page_data.satellite_detail, 14, 116);
        page_data.utc = ui_label(panel, "--:--:--Z", &lv_font_montserrat_14, UI_TEXT);
        lv_obj_set_pos(page_data.utc, 14, 134);
        page_data.stream = ui_label(panel, "-- bps",
                                    &lv_font_montserrat_12, UI_MUTED);
        lv_obj_set_pos(page_data.stream, 14, 154);
    }

    void build_position_card(lv_obj_t *root)
    {
        lv_obj_t *panel = card(root, 172, 8, 300, 78);
        caption(panel, "POSITION", 14, 8, UI_ACCENT);
        caption(panel, "LAT", 14, 29);
        caption(panel, "LON", 14, 53);
        page_data.latitude = reading(panel, "--", 58, 27, 226);
        page_data.longitude = reading(panel, "--", 58, 51, 226);
    }

    void build_metrics_card(lv_obj_t *root)
    {
        lv_obj_t *panel = card(root, 172, 94, 300, 88);
        metric(panel, "ALTITUDE", &page_data.altitude, 14, 6);
        metric(panel, "SPEED", &page_data.speed, 156, 6);
        metric(panel, "COURSE", &page_data.course, 14, 47);
        metric(panel, "HDOP", &page_data.hdop, 156, 47);
    }

    void build_views(lv_obj_t *root)
    {
        for (auto &view : page_data.views)
            view = ui_surface(root, 0, 0, 480, 184, UI_BG);
        build_status_card(page_data.views[0]);
        build_position_card(page_data.views[0]);
        build_metrics_card(page_data.views[0]);
        gps_visuals::state = {};
        auto &visuals = gps_visuals::state;
        visuals.data = &page_data.snapshot;
        visuals.sky = card(page_data.views[1], 8, 8, 464, 174);
        lv_obj_add_event_cb(visuals.sky, gps_visuals::draw_sky, LV_EVENT_DRAW_MAIN, nullptr);
        visuals.signals = card(page_data.views[2], 8, 8, 464, 174);
        lv_obj_add_event_cb(visuals.signals, gps_visuals::draw_signals, LV_EVENT_DRAW_MAIN, nullptr);
        visuals.previous = button(visuals.signals, LV_SYMBOL_LEFT, 307, 5, 32, 28);
        visuals.next = button(visuals.signals, LV_SYMBOL_RIGHT, 417, 5, 32, 28);
        visuals.page_label = reading(visuals.signals, "1 / 1", 345, 12, 66);
        lv_obj_set_style_text_align(visuals.page_label, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_add_event_cb(visuals.previous, gps_visuals::paging_event, LV_EVENT_CLICKED, nullptr);
        lv_obj_add_event_cb(visuals.next, gps_visuals::paging_event, LV_EVENT_CLICKED, &visuals);
        constexpr const char *names[] = {"DATA", "SKY", "SIGNAL"};
        for (unsigned i = 0; i < 3; ++i)
        {
            page_data.tabs[i] = button(root, names[i], 8 + i * 156, 190, 152, 28);
            lv_obj_add_event_cb(page_data.tabs[i], tab_event, LV_EVENT_CLICKED, reinterpret_cast<void *>(uintptr_t(i)));
        }
        gps_visuals::update_paging();
        show_view(0, false);
    }
} // namespace

// Background receiver API, also used by the home status bar.
namespace factory_status
{
    void start_gps()
    {
        if (!gps_mutex)
            gps_mutex = xSemaphoreCreateMutex();
        if (!gps_mutex)
        {
            gps_error = ESP_ERR_NO_MEM;
            ESP_LOGE(kLogTag, "Cannot create GPS mutex");
        }
        if (gps_mutex && !gps_task_handle &&
            xTaskCreate(gps_task, "factory_gps", 6144, nullptr, 4, &gps_task_handle) != pdPASS)
        {
            gps_error = ESP_ERR_NO_MEM;
            ESP_LOGE(kLogTag, "Cannot create GPS task");
        }
    }

    bool gps_fixed() { return has_fix.load(); }

    esp_err_t gps_last_error() { return gps_error.load(); }

    esp_err_t gps_diagnostics(bsp::GpsDiagnostics &diagnostics)
    {
        if (!gps_mutex)
            return ESP_ERR_INVALID_STATE;
        xSemaphoreTake(gps_mutex, portMAX_DELAY);
        diagnostics = gps_diagnostic_data;
        const bool initialized = gps_initialized;
        xSemaphoreGive(gps_mutex);
        return initialized ? ESP_OK : ESP_ERR_INVALID_STATE;
    }

    bool gps_snapshot(bsp::GpsData &data)
    {
        if (!gps_mutex)
            return false;
        xSemaphoreTake(gps_mutex, portMAX_DELAY);
        data = gps_data;
        const bool initialized = gps_initialized;
        xSemaphoreGive(gps_mutex);
        return initialized;
    }
} // namespace factory_status

// Page lifecycle callbacks.
extern "C" void factory_gps_page_create(Page *page)
{
    ui_style_page(page);
    page_data = {};
    build_views(page->root);
}

extern "C" void factory_gps_page_enter(Page *page)
{
    lv_obj_set_style_opa(page->root, LV_OPA_COVER, 0);
    page_data.initialized = factory_status::gps_snapshot(page_data.snapshot);
    ESP_LOGI(kLogTag, "Enter GPS page: background receiver ready=%d", page_data.initialized);
    page_data.log_pending = true;
    page_data.last_log_sequence = page_data.snapshot.sequence;
    update_state(page_data.snapshot, page_data.initialized);
    update_snapshot(page_data.snapshot);
    update_receiver();
    show_view(0);
}

extern "C" void factory_gps_page_timer(Page *)
{
    page_data.initialized = factory_status::gps_snapshot(page_data.snapshot);
    update_state(page_data.snapshot, page_data.initialized);
    update_snapshot(page_data.snapshot);
    update_receiver();
    log_gps(factory_status::gps_last_error());
}
