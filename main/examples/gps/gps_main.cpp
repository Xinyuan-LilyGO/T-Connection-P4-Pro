#include <device.hpp>
#include <esp_check.h>
#include <esp_log.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <cstdio>

namespace
{
    void logGpsData(const bsp::GpsData &data, std::uint32_t previous_sequence)
    {
        ESP_LOGI("gps", "GPS snapshot: sequence=%lu new_records=%lu (latest per sentence, UTC)",
                 static_cast<unsigned long>(data.sequence),
                 static_cast<unsigned long>(data.sequence - previous_sequence));
        if (data.rmc.received)
        {
            const auto &r = data.rmc;
            ESP_LOGI("gps", "RMC: UTC %04u-%02u-%02u %02u:%02u:%02u.%03u date_valid=%d time_valid=%d fix=%d status=%c mode=%c",
                     unsigned(r.date.year), unsigned(r.date.month), unsigned(r.date.day),
                     unsigned(r.utc.hour), unsigned(r.utc.minute), unsigned(r.utc.second), unsigned(r.utc.millisecond),
                     r.date.valid, r.utc.valid, r.valid, r.status, r.mode);
            ESP_LOGI("gps", "RMC: lat=%.7f lon=%.7f speed=%.2f knots / %.2f km/h course=%.2f deg",
                     r.position.latitude_deg, r.position.longitude_deg, r.speed_knots, r.speed_kmh, r.course_deg);
        }
        else
            ESP_LOGI("gps", "RMC: not received");

        if (data.gga.received)
        {
            const auto &g = data.gga;
            ESP_LOGI("gps", "GGA: UTC %02u:%02u:%02u.%03u time_valid=%d fix=%d quality=%u satellites_used=%u",
                     unsigned(g.utc.hour), unsigned(g.utc.minute), unsigned(g.utc.second), unsigned(g.utc.millisecond),
                     g.utc.valid, g.valid, unsigned(g.quality), unsigned(g.satellites_used));
            ESP_LOGI("gps", "GGA: lat=%.7f lon=%.7f altitude=%.2f m geoid_separation=%.2f m HDOP=%.2f",
                     g.position.latitude_deg, g.position.longitude_deg, g.altitude_m, g.geoid_separation_m, g.hdop);
        }
        else
            ESP_LOGI("gps", "GGA: not received");

        static constexpr const char *systems[]{"GPS/QZSS", "GLONASS", "BeiDou"};
        for (unsigned i = 0; i < data.gsa.size(); ++i)
        {
            const auto &g = data.gsa[i];
            if (!g.received)
            {
                ESP_LOGI("gps", "GSA %s: not received", systems[i]);
                continue;
            }
            char ids[96]{};
            std::size_t used = 0;
            for (const auto id : g.satellite_ids)
            {
                if (!id)
                    continue;
                // At most 12 uint16 IDs, each needing up to 7 characters.
                const int count = std::snprintf(ids + used, sizeof(ids) - used, "%s%u",
                                                used ? ", " : "", unsigned(id));
                if (count < 0 || static_cast<std::size_t>(count) >= sizeof(ids) - used)
                    break;
                used += static_cast<std::size_t>(count);
            }
            ESP_LOGI("gps", "GSA %s: mode=%c fix_type=%u (1=no fix,2=2D,3=3D) system_id=%u PDOP=%.2f HDOP=%.2f VDOP=%.2f",
                     systems[i], g.mode, unsigned(g.fix_type), unsigned(g.system_id), g.pdop, g.hdop, g.vdop);
            ESP_LOGI("gps", "GSA %s: satellite_ids=[%s]", systems[i], used ? ids : "none");
        }
        for (unsigned i = 0; i < data.gsv.size(); ++i)
        {
            const auto &g = data.gsv[i];
            if (!g.received)
            {
                ESP_LOGI("gps", "GSV %s: no complete group received", systems[i]);
                continue;
            }
            ESP_LOGI("gps", "GSV %s: satellites_visible=%u listed=%u",
                     systems[i], unsigned(g.satellites_visible), unsigned(g.satellite_count));
            for (unsigned j = 0; j < g.satellite_count; ++j)
            {
                const auto &sat = g.satellites[j];
                ESP_LOGI("gps", "GSV %s: ID=%u elevation=%.0f deg azimuth=%.0f deg C/N0=%.0f dB-Hz",
                         systems[i], unsigned(sat.id), sat.elevation_deg, sat.azimuth_deg, sat.cn0_db_hz);
            }
        }
        if (data.vtg.received)
        {
            const auto &v = data.vtg;
            ESP_LOGI("gps", "VTG: valid=%d mode=%c course=%.2f deg speed=%.2f knots / %.2f km/h",
                     v.valid, v.mode, v.course_deg, v.speed_knots, v.speed_kmh);
        }
        else
            ESP_LOGI("gps", "VTG: not received");

        if (data.gll.received)
        {
            const auto &g = data.gll;
            ESP_LOGI("gps", "GLL: UTC %02u:%02u:%02u.%03u time_valid=%d fix=%d lat=%.7f lon=%.7f",
                     unsigned(g.utc.hour), unsigned(g.utc.minute), unsigned(g.utc.second), unsigned(g.utc.millisecond),
                     g.utc.valid, g.valid, g.position.latitude_deg, g.position.longitude_deg);
        }
        else
            ESP_LOGI("gps", "GLL: not received");

        if (data.zda.received)
        {
            const auto &z = data.zda;
            ESP_LOGI("gps", "ZDA: UTC %04u-%02u-%02u %02u:%02u:%02u.%03u date_valid=%d time_valid=%d",
                     unsigned(z.date.year), unsigned(z.date.month), unsigned(z.date.day),
                     unsigned(z.utc.hour), unsigned(z.utc.minute), unsigned(z.utc.second), unsigned(z.utc.millisecond),
                     z.date.valid, z.utc.valid);
        }
        else
            ESP_LOGI("gps", "ZDA: not received");
    }

    void logDiagnostics(bsp::L76kDevice &l76k)
    {
        static bsp::GpsDiagnostics diagnostics;
        const auto error = l76k.get_diagnostics(diagnostics);
        if (error != ESP_OK)
        {
            ESP_LOGW("gps", "diagnostics: %s", esp_err_to_name(error));
            return;
        }
        const auto &s = diagnostics.statistics;
        ESP_LOGI("gps", "RX diagnostics: baud=%lu RX_level=%d WUP_level=%d bytes=%lu frames=%lu checksum_ok=%lu published=%lu bad_checksum=%lu malformed=%lu unsupported=%lu overflow=%lu",
                 static_cast<unsigned long>(diagnostics.host_baudrate), diagnostics.rx_level, diagnostics.wakeup_level,
                 static_cast<unsigned long>(s.received_bytes), static_cast<unsigned long>(s.framed_sentences),
                 static_cast<unsigned long>(s.checksum_valid_sentences), static_cast<unsigned long>(s.published_records),
                 static_cast<unsigned long>(s.checksum_errors), static_cast<unsigned long>(s.malformed_sentences),
                 static_cast<unsigned long>(s.unsupported_sentences), static_cast<unsigned long>(s.overflows));
        if (s.last_malformed[0])
            ESP_LOGW("gps", "Latest malformed NMEA (retained until next rejection): %s", s.last_malformed.data());
        if (s.last_unsupported[0])
            ESP_LOGI("gps", "Latest unsupported NMEA (retained until next rejection): %s", s.last_unsupported.data());
        if (!s.received_bytes)
        {
            ESP_LOGW("gps", "No UART bytes: check module VCC/RESET/WAKE_UP, RX wiring and actual module baudrate; satellite fix is not required for NMEA output");
            return;
        }
        char text[33]{};
        for (unsigned i = 0; i < s.last_rx_size; ++i)
            text[i] = s.last_rx[i] >= 32 && s.last_rx[i] <= 126 ? static_cast<char>(s.last_rx[i]) : '.';
        ESP_LOGI("gps", "Latest RX chunk (first %u bytes, nonprintable='.'): %s", unsigned(s.last_rx_size), text);
        ESP_LOG_BUFFER_HEX_LEVEL("gps", s.last_rx.data(), s.last_rx_size, ESP_LOG_INFO);
        if (!s.checksum_valid_sentences)
            ESP_LOGW("gps", "Bytes received but no checksum-valid NMEA: check baudrate, signal integrity and raw data format");
        else if (!s.published_records)
            ESP_LOGW("gps", "Checksum-valid NMEA received but no supported complete records: inspect raw sentences and malformed/unsupported counters");
    }
}

extern "C" void app_main(void)
{
    auto &l76k = bsp::get_l76k();
    // Match the same-board reference: wake GPIO9, then start at default 9600.
    // If the module is known to remain at 115200, use {115200, 115200} here.
    static bsp::GpsConfig gps_config{};
    ESP_ERROR_CHECK(l76k.init(gps_config));
    // Optional runtime change, verified with NMEA at the new speed:
    // ESP_ERROR_CHECK(l76k.set_baudrate(115200));
    // After a host-only restart use l76k.init({115200, 115200}) if the module
    // remains at 115200. l76k.deinit() does not restore module configuration.
    static bsp::GpsData data;
    auto last_log = xTaskGetTickCount();
    std::uint32_t last_sequence = 0;
    for (;;)
    {
        const auto error = l76k.read(data, 1000);
        const auto now = xTaskGetTickCount();
        if (now - last_log >= pdMS_TO_TICKS(5000))
        {
            // Keep draining UART between dumps. Each record retains its latest
            // value; new_records=0 means no snapshot updates since the last dump.
            logGpsData(data, last_sequence);
            logDiagnostics(l76k);
            last_sequence = data.sequence;
            last_log = xTaskGetTickCount();
        }
        if (error == ESP_ERR_TIMEOUT)
            continue;
        if (error != ESP_OK)
        {
            ESP_LOGW("gps", "read: %s", esp_err_to_name(error));
            vTaskDelay(pdMS_TO_TICKS(100));
            continue;
        }
    }
}
