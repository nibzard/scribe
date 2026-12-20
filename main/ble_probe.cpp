// ABOUTME: TEST ONLY. BLE keyboard spike of docs/plans/ble-keyboard.md, Phase 0. Not for a release.
// ABOUTME: Scans for HID keyboards, connects, logs the GATT table, and logs the boot keyboard reports.
#include "ble_probe.h"

#include <esp_heap_caps.h>
#include <esp_log.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <host/ble_gap.h>
#include <host/ble_gatt.h>
#include <host/ble_hs.h>
#include <host/ble_hs_adv.h>
#include <host/ble_hs_mbuf.h>
#include <host/ble_uuid.h>
#include <host/util/util.h>
#include <nimble/hci_common.h>
#include <nimble/nimble_port.h>
#include <nimble/nimble_port_freertos.h>
#include <os/os_mbuf.h>

#include <array>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

// The ESP-IDF tree has no header for this function. The example blecent declares it too.
extern "C" void ble_store_config_init(void);

namespace {

const char* TAG = "SCRIBE_BLE_PROBE";

constexpr uint16_t kHidService = 0x1812;
constexpr uint16_t kHidInfo = 0x2A4A;
constexpr uint16_t kReportMap = 0x2A4B;
constexpr uint16_t kControlPoint = 0x2A4C;
constexpr uint16_t kReport = 0x2A4D;
constexpr uint16_t kProtocolMode = 0x2A4E;
constexpr uint16_t kBootKeyboardInput = 0x2A22;
constexpr uint16_t kBatteryService = 0x180F;
constexpr uint16_t kBatteryLevel = 0x2A19;
constexpr uint16_t kAppearanceKeyboard = 961;

// The probe keeps a keyboard for this time, then it scans again.
constexpr int64_t kSessionUs = 120 * 1000 * 1000;
constexpr int kConnectTimeoutMs = 30000;
constexpr int kConnectAttemptsPerKeyboard = 4;
// One scan cycle. The scan restarts, thus the controller reports every device again. A
// keyboard that goes into pairing mode shows in the next cycle.
constexpr int kScanCycleMs = 12000;

const ble_uuid16_t kBatteryLevelUuid = {{BLE_UUID_TYPE_16}, kBatteryLevel};

struct Probed {
    ble_addr_t addr;
    int attempts;
};

// The packets of a device that the probe examined. A device sends its advertisement and,
// with an active scan, a scan response. The name and the service list are often in the
// scan response only.
struct Seen {
    ble_addr_t addr;
    bool adv = false;
    bool scan_rsp = false;
    bool target = false;
};

// The handles of the HID service of the connected keyboard
struct HidHandles {
    uint16_t start = 0, end = 0;
    uint16_t battery_start = 0, battery_end = 0;
    bool valid = false;
    uint16_t hid_info = 0;
    uint16_t report_map = 0;
    uint16_t control_point = 0;
    uint16_t protocol_mode = 0;
    uint8_t protocol_mode_props = 0;
    uint16_t report = 0;
    int report_count = 0;
    uint16_t boot_input = 0;
    uint16_t battery_level = 0;
};

// The GATT requests of the probe, one after the other. NimBLE has a small number of
// parallel GATT procedures.
enum class Step {
    ReadReportMap, ReadHidInfo, ReadProtocolMode, ReadBattery,
    WriteProtocolMode, WriteControlPoint, Subscribe, Done
};

uint8_t g_own_addr_type = BLE_ADDR_PUBLIC;
ble_addr_t g_peer_addr = {};
bool g_connected = false;
uint16_t g_conn_handle = 0;
int64_t g_connect_us = 0;
int g_reports = 0;
int g_subscribe_tries = 0;
Step g_step = Step::Done;
HidHandles g_hid;
std::vector<Probed> g_probed;
std::vector<Seen> g_seen;
esp_timer_handle_t g_session_timer = nullptr;

esp_timer_handle_t g_scan_timer = nullptr;

std::string addrStr(const ble_addr_t& a) {
    const char* type = "other";
    switch (a.type) {
        case BLE_ADDR_PUBLIC: type = "public"; break;
        case BLE_ADDR_RANDOM: type = "random"; break;
        case BLE_ADDR_PUBLIC_ID: type = "public-id"; break;
        case BLE_ADDR_RANDOM_ID: type = "random-id"; break;
        default: break;
    }
    char buf[32];
    snprintf(buf, sizeof buf, "%02x:%02x:%02x:%02x:%02x:%02x/%s", a.val[5], a.val[4], a.val[3],
             a.val[2], a.val[1], a.val[0], type);
    return buf;
}

std::string uuidStr(const ble_uuid_any_t& u) {
    char buf[48];
    if (u.u.type == BLE_UUID_TYPE_16) {
        snprintf(buf, sizeof buf, "0x%04x", u.u16.value);
        return buf;
    }
    if (u.u.type == BLE_UUID_TYPE_128) {
        char* p = buf;
        for (int i = 15; i >= 0; --i) {
            p += snprintf(p, 4, "%02x", u.u128.value[i]);
        }
        return buf;
    }
    snprintf(buf, sizeof buf, "type %u", u.u.type);
    return buf;
}

std::string hexStr(const uint8_t* data, size_t len, size_t max = 24) {
    std::string s;
    char buf[24];
    for (size_t i = 0; i < len && i < max; ++i) {
        snprintf(buf, sizeof buf, "%02x ", data[i]);
        s += buf;
    }
    if (len > max) {
        snprintf(buf, sizeof buf, "...(%u)", static_cast<unsigned>(len));
        s += buf;
    }
    return s;
}

void logHeap(const char* why) {
    TaskHandle_t host = xTaskGetHandle("nimble_host");
    ESP_LOGI(TAG, "heap %s: free=%u internal=%u largest-internal=%u min-free=%u nimble_host hwm=%u", why,
             static_cast<unsigned>(esp_get_free_heap_size()),
             static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)),
             static_cast<unsigned>(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL)),
             static_cast<unsigned>(esp_get_minimum_free_heap_size()),
             host ? static_cast<unsigned>(uxTaskGetStackHighWaterMark(host)) : 0);
}

bool sameAddr(const ble_addr_t& a, const ble_addr_t& b) {
    return memcmp(a.val, b.val, 6) == 0;
}

bool g_connecting = false;

Seen& trackSeen(const ble_addr_t& addr) {
    for (Seen& s : g_seen) {
        if (sameAddr(s.addr, addr)) return s;
    }
    g_seen.push_back({});
    g_seen.back().addr = addr;
    return g_seen.back();
}

bool nameIsKeyboard(const ble_hs_adv_fields& f) {
    if (!f.name || f.name_len == 0) return false;
    std::string name(reinterpret_cast<const char*>(f.name), f.name_len);
    for (char& c : name) c = static_cast<char>(tolower(c));
    return name.find("keyboard") != std::string::npos || name.find("k380") != std::string::npos ||
           name.find("mx keys") != std::string::npos || name.find("mx mchncl") != std::string::npos;
}

int attemptsOf(const ble_addr_t& a) {
    for (const Probed& p : g_probed) {
        if (sameAddr(p.addr, a)) return p.attempts;
    }
    return 0;
}

void countAttempt(const ble_addr_t& a) {
    for (Probed& p : g_probed) {
        if (sameAddr(p.addr, a)) {
            ++p.attempts;
            return;
        }
    }
    g_probed.push_back({a, 1});
}

bool advertisementIsKeyboard(const ble_hs_adv_fields& f) {
    for (int i = 0; i < f.num_uuids16; ++i) {
        if (f.uuids16[i].value == kHidService) return true;
    }
    return f.appearance_is_present && f.appearance == kAppearanceKeyboard;
}

void startScan();
void nextStep();
void advance() {
    g_step = static_cast<Step>(static_cast<int>(g_step) + 1);
    nextStep();
}

int onRead(uint16_t conn_handle, const ble_gatt_error* error, ble_gatt_attr* attr, void* arg) {
    const char* what = static_cast<const char*>(arg);
    if (error->status != 0) {
        ESP_LOGW(TAG, "read %s: FAIL status=%d", what, error->status);
        advance();
        return 0;
    }
    uint16_t len = OS_MBUF_PKTLEN(attr->om);
    uint8_t data[128] = {};
    uint16_t copied = 0;
    ble_hs_mbuf_to_flat(attr->om, data, sizeof data, &copied);
    if (strcmp(what, "HID info") == 0 && copied >= 4) {
        ESP_LOGI(TAG, "read HID info: bcdHID=0x%02x%02x country=%u flags=0x%02x "
                      "(bit0 normally connectable, bit1 remote wake, bit2 normally connectable)",
                 data[1], data[0], data[2], data[3]);
    } else if (strcmp(what, "protocol mode") == 0 && copied >= 1) {
        ESP_LOGI(TAG, "read protocol mode: %s (%u)", data[0] == 0 ? "boot" : "report", data[0]);
    } else if (strcmp(what, "battery") == 0 && copied >= 1) {
        ESP_LOGI(TAG, "read battery level: %u %%", data[0]);
    } else {
        ESP_LOGI(TAG, "read %s: len=%u data=%s", what, len, hexStr(data, copied, 64).c_str());
    }
    advance();
    return 0;
}

int onWrite(uint16_t conn_handle, const ble_gatt_error* error, ble_gatt_attr* attr, void* arg) {
    const char* what = static_cast<const char*>(arg);
    if (error->status != 0) {
        ESP_LOGW(TAG, "write %s: FAIL status=%d attr=%d", what, error->status, error->att_handle);
    } else {
        ESP_LOGI(TAG, "write %s: OK attr=%d", what, attr->handle);
    }
    advance();
    return 0;
}

void nextStep() {
    int rc = 0;
    switch (g_step) {
        case Step::ReadReportMap:
            if (g_hid.report_map) {
                ESP_LOGI(TAG, "step: read the report map (attr %d)", g_hid.report_map);
                rc = ble_gattc_read(g_conn_handle, g_hid.report_map, onRead, (void*)"report map");
                break;
            }
            advance();
            return;
        case Step::ReadHidInfo:
            if (g_hid.hid_info) {
                ESP_LOGI(TAG, "step: read HID info (attr %d)", g_hid.hid_info);
                rc = ble_gattc_read(g_conn_handle, g_hid.hid_info, onRead, (void*)"HID info");
                break;
            }
            advance();
            return;
        case Step::ReadProtocolMode:
            if (g_hid.protocol_mode) {
                ESP_LOGI(TAG, "step: read protocol mode (attr %d)", g_hid.protocol_mode);
                rc = ble_gattc_read(g_conn_handle, g_hid.protocol_mode, onRead, (void*)"protocol mode");
                break;
            }
            advance();
            return;
        case Step::ReadBattery:
            if (g_hid.battery_level) {
                ESP_LOGI(TAG, "step: read battery level (attr %d)", g_hid.battery_level);
                rc = ble_gattc_read(g_conn_handle, g_hid.battery_level, onRead, (void*)"battery");
                break;
            }
            advance();
            return;
        case Step::WriteProtocolMode:
            if (g_hid.protocol_mode && g_hid.boot_input) {
                static const uint8_t boot = 0;
                if (g_hid.protocol_mode_props & BLE_GATT_CHR_F_WRITE_NO_RSP) {
                    rc = ble_gattc_write_no_rsp_flat(g_conn_handle, g_hid.protocol_mode, &boot, 1);
                    if (rc) ESP_LOGW(TAG, "boot mode command failed: rc=%d", rc);
                } else if (g_hid.protocol_mode_props & BLE_GATT_CHR_F_WRITE) {
                    rc = ble_gattc_write_flat(g_conn_handle, g_hid.protocol_mode, &boot, 1, onWrite,
                                              (void*)"protocol mode = boot");
                    break;
                }
            }
            advance();
            return;
        case Step::WriteControlPoint:
            if (g_hid.control_point) {
                static const uint8_t exit_suspend = 1;
                rc = ble_gattc_write_no_rsp_flat(g_conn_handle, g_hid.control_point, &exit_suspend, 1);
                if (rc) ESP_LOGW(TAG, "exit suspend command failed: rc=%d", rc);
            }
            advance();
            return;
        case Step::Subscribe:
            if (g_hid.boot_input) {
                ESP_LOGI(TAG, "try %d: subscribe to the boot keyboard input (attr %d)", g_subscribe_tries,
                         g_hid.boot_input);
                rc = ble_gattc_register_for_notification(g_conn_handle, g_hid.boot_input);
                if (rc != 0) {
                    ESP_LOGW(TAG, "subscribe did not start: rc=%d", rc);
                }
            } else {
                ESP_LOGW(TAG, "the keyboard has NO Boot Keyboard Input Report (0x2A22). "
                              "Report characteristics: %d. The report protocol needs a parser.",
                         g_hid.report_count);
            }
            g_step = Step::Done;
            return;
        case Step::Done:
        default:
            return;
    }
    if (rc != 0) {
        ESP_LOGW(TAG, "step %d did not start: rc=%d", static_cast<int>(g_step), rc);
        advance();
    }
}

void logHidSummary() {
    ESP_LOGI(TAG, "HID summary: protocol_mode=%d props=0x%02x boot_input=%d reports=%d report_map=%d "
                  "control_point=%d hid_info=%d battery=%d",
             g_hid.protocol_mode, g_hid.protocol_mode_props, g_hid.boot_input, g_hid.report_count,
             g_hid.report_map, g_hid.control_point, g_hid.hid_info, g_hid.battery_level);
    if (g_hid.boot_input) {
        ESP_LOGI(TAG, "R3: the keyboard HAS the boot protocol (0x2A22)");
    } else {
        ESP_LOGI(TAG, "R3: the keyboard has NO boot protocol");
    }
}

int onChrDisc(uint16_t, const ble_gatt_error*, const ble_gatt_chr*, void*);

void discoverHid(uint16_t handle) {
    int rc = ble_gattc_disc_all_chrs(handle, g_hid.start, g_hid.end, onChrDisc, nullptr);
    if (rc) ESP_LOGE(TAG, "HID discovery failed: rc=%d", rc);
}

int onBatteryChr(uint16_t conn_handle, const ble_gatt_error* error, const ble_gatt_chr* chr, void* arg) {
    if (error->status == 0 && chr) {
        g_hid.battery_level = chr->val_handle;
    } else if (error->status && g_connected && conn_handle == g_conn_handle) {
        discoverHid(conn_handle);
    }
    return 0;
}

int onChrDisc(uint16_t conn_handle, const ble_gatt_error* error, const ble_gatt_chr* chr, void* arg) {
    if (error->status != 0) {
        if (error->status == BLE_HS_EDONE) {
            logHidSummary();
            ++g_subscribe_tries;
            g_step = Step::ReadReportMap;
            nextStep();
        } else {
            ESP_LOGW(TAG, "characteristic discovery: status=%d", error->status);
        }
        return 0;
    }
    const uint16_t u = chr->uuid.u.type == BLE_UUID_TYPE_16 ? chr->uuid.u16.value : 0;
    ESP_LOGI(TAG, "  chr val=%d uuid=%s props=0x%02x%s%s%s", chr->val_handle, uuidStr(chr->uuid).c_str(),
             chr->properties, (chr->properties & BLE_GATT_CHR_F_READ) ? " read" : "",
             (chr->properties & BLE_GATT_CHR_F_WRITE) ? " write" : "",
             (chr->properties & BLE_GATT_CHR_F_NOTIFY) ? " notify" : "");
    switch (u) {
        case kHidInfo: g_hid.hid_info = chr->val_handle; break;
        case kReportMap: g_hid.report_map = chr->val_handle; break;
        case kControlPoint: g_hid.control_point = chr->val_handle; break;
        case kProtocolMode:
            g_hid.protocol_mode = chr->val_handle;
            g_hid.protocol_mode_props = chr->properties;
            break;
        case kReport:
            if (g_hid.report == 0) g_hid.report = chr->val_handle;
            ++g_hid.report_count;
            break;
        case kBootKeyboardInput: g_hid.boot_input = chr->val_handle; break;
        default: break;
    }
    return 0;
}

int onSvcDisc(uint16_t conn_handle, const ble_gatt_error* error, const ble_gatt_svc* svc, void* arg) {
    if (error->status != 0) {
        if (error->status != BLE_HS_EDONE || !g_hid.valid) {
            ESP_LOGW(TAG, "HID service unavailable: status=%d", error->status);
            return 0;
        }
        // Run one ATT procedure at a time on the fixed bearer.
        if (g_hid.battery_start &&
            !ble_gattc_disc_chrs_by_uuid(conn_handle, g_hid.battery_start, g_hid.battery_end,
                                         &kBatteryLevelUuid.u, onBatteryChr, nullptr)) return 0;
        discoverHid(conn_handle);
        return 0;
    }
    const uint16_t u = svc->uuid.u.type == BLE_UUID_TYPE_16 ? svc->uuid.u16.value : 0;
    ESP_LOGI(TAG, "service %s handles %d-%d", uuidStr(svc->uuid).c_str(), svc->start_handle, svc->end_handle);
    if (u == kHidService) {
        g_hid.valid = true;
        g_hid.start = svc->start_handle;
        g_hid.end = svc->end_handle;
    } else if (u == kBatteryService) {
        g_hid.battery_start = svc->start_handle;
        g_hid.battery_end = svc->end_handle;
    }
    return 0;
}

void onSessionEnd(void*) {
    if (!g_connected) return;
    ESP_LOGI(TAG, "session of %lld s is over: terminate (reports=%d)",
             static_cast<long long>((esp_timer_get_time() - g_connect_us) / 1000000), g_reports);
    logHeap("end of the session");
    ble_gap_terminate(g_conn_handle, BLE_ERR_REM_USER_CONN_TERM);
}

void onHeapTimer(void*) { logHeap("periodic"); }

void scanAgain(void*) { startScan(); }

int gapEvent(struct ble_gap_event* event, void* arg) {
    struct ble_hs_adv_fields fields;
    int rc;
    switch (event->type) {
        case BLE_GAP_EVENT_CONNECT:
            g_connecting = false;
            if (event->connect.status != 0) {
                ESP_LOGE(TAG, "connect FAILED: status=%d", event->connect.status);
                g_connected = false;
                startScan();
                return 0;
            }
            g_connected = true;
            g_conn_handle = event->connect.conn_handle;
            g_connect_us = esp_timer_get_time();
            g_reports = 0;
            g_subscribe_tries = 0;
            g_hid = HidHandles{};
            g_step = Step::Done;
            {
                struct ble_gap_conn_desc desc;
                if (ble_gap_conn_find(g_conn_handle, &desc) == 0) {
                    ESP_LOGI(TAG, "CONNECTED: handle=%d peer=%s itvl=%d (x1.25ms) latency=%d",
                             g_conn_handle, addrStr(desc.peer_id_addr).c_str(), desc.conn_itvl,
                             desc.conn_latency);
                } else {
                    ESP_LOGI(TAG, "CONNECTED: handle=%d", g_conn_handle);
                }
            }
            esp_timer_start_once(g_session_timer, kSessionUs);
            rc = ble_gap_security_initiate(g_conn_handle);
            if (rc && rc != BLE_HS_EALREADY) {
                ESP_LOGE(TAG, "pairing did not start: rc=%d", rc);
                ble_gap_terminate(g_conn_handle, BLE_ERR_REM_USER_CONN_TERM);
            }
            return 0;

        case BLE_GAP_EVENT_DISCONNECT:
            ESP_LOGI(TAG, "DISCONNECTED: reason=%d after %lld ms, reports=%d, tries=%d",
                     event->disconnect.reason,
                     static_cast<long long>((esp_timer_get_time() - g_connect_us) / 1000), g_reports,
                     g_subscribe_tries);
            g_connected = false;
            g_connecting = false;
            g_step = Step::Done;
            esp_timer_stop(g_session_timer);
            if (!ble_gap_disc_active()) {
                esp_timer_start_once(g_scan_timer, 2000000);
            }
            return 0;

        case BLE_GAP_EVENT_DISC: {
            if (ble_hs_adv_parse_fields(&fields, event->disc.data, event->disc.length_data) != 0) {
                return 0;
            }
            const bool scan_rsp = event->disc.event_type == BLE_HCI_ADV_RPT_EVTYPE_SCAN_RSP;
            const bool connectable = event->disc.event_type == BLE_HCI_ADV_RPT_EVTYPE_ADV_IND ||
                                     event->disc.event_type == BLE_HCI_ADV_RPT_EVTYPE_DIR_IND;
            // The keyboard can show in the advertisement or in the scan response only.
            const bool keyboard_now = advertisementIsKeyboard(fields) || nameIsKeyboard(fields);
            Seen& seen = trackSeen(event->disc.addr);
            const bool log_this = scan_rsp ? !seen.scan_rsp : !seen.adv;
            if (scan_rsp) {
                seen.scan_rsp = true;
            } else {
                seen.adv = true;
            }
            // Limit automatic pairing to the keyboard under test.
            constexpr char target[] = "MX MCHNCL";
            seen.target |= fields.name && fields.name_len == sizeof(target) - 1 &&
                           memcmp(fields.name, target, sizeof(target) - 1) == 0;
            if (log_this) {
                std::string name = fields.name
                                       ? std::string(reinterpret_cast<const char*>(fields.name), fields.name_len)
                                       : "(no name)";
                std::string uuids;
                char buf[10];
                for (int i = 0; i < fields.num_uuids16; ++i) {
                    snprintf(buf, sizeof buf, "0x%04x ", fields.uuids16[i].value);
                    uuids += buf;
                }
                ESP_LOGI(TAG, "%s %s rssi=%d %s name='%s' appearance=%u%s uuids=[%s]%s",
                         scan_rsp ? "scan-rsp" : "adv    ", addrStr(event->disc.addr).c_str(), event->disc.rssi,
                         connectable ? "connectable" : "not-connectable", name.c_str(),
                         fields.appearance_is_present ? fields.appearance : 0,
                         fields.appearance_is_present ? "" : "(none)", uuids.c_str(),
                         keyboard_now ? "  <== KEYBOARD" : "");
                if (connectable || keyboard_now) {
                    ESP_LOGI(TAG, "   raw (%u bytes): %s", event->disc.length_data,
                             hexStr(event->disc.data, event->disc.length_data, 62).c_str());
                }
                if (keyboard_now) {
                    // Phase 0, R7: compare this line before and after a restart of the keyboard.
                    ESP_LOGI(TAG, "KEYBOARD ADDRESS: %s  rssi=%d", addrStr(event->disc.addr).c_str(),
                             event->disc.rssi);
                }
            }
            if (seen.target && connectable && !g_connected && !g_connecting &&
                attemptsOf(event->disc.addr) < kConnectAttemptsPerKeyboard) {
                // NimBLE rejects a connection while discovery owns the central role.
                rc = ble_gap_disc_cancel();
                if (rc != 0) {
                    ESP_LOGW(TAG, "scan cancellation failed: rc=%d", rc);
                    return 0;
                }
                countAttempt(event->disc.addr);
                g_peer_addr = event->disc.addr;
                struct ble_gap_conn_params params = {};
                params.scan_itvl = 16;
                params.scan_window = 16;
                params.itvl_min = 6;    // 7.5 ms
                params.itvl_max = 12;   // 15 ms
                params.latency = 0;
                params.supervision_timeout = 400;
                esp_timer_stop(g_scan_timer);
                rc = ble_gap_connect(g_own_addr_type, &event->disc.addr, kConnectTimeoutMs, &params,
                                     gapEvent, nullptr);
                if (rc == 0) {
                    g_connecting = true;
                    ESP_LOGI(TAG, "connecting to the keyboard (timeout %d ms)...", kConnectTimeoutMs);
                } else {
                    ESP_LOGW(TAG, "connect did not start: rc=%d", rc);
                    esp_timer_start_once(g_scan_timer, 2000000);
                }
            }
            return 0;
        }

        case BLE_GAP_EVENT_DISC_COMPLETE:
            if (!g_connected && !g_connecting) {
                ESP_LOGI(TAG, "scan cycle ended: reason=%d. Scan again in 1 s.", event->disc_complete.reason);
                esp_timer_start_once(g_scan_timer, 1000000);
            }
            return 0;

        case BLE_GAP_EVENT_ENC_CHANGE: {
            struct ble_gap_sec_state sec = {};
            struct ble_gap_conn_desc desc;
            if (ble_gap_conn_find(g_conn_handle, &desc) == 0) {
                sec = desc.sec_state;
            }
            ESP_LOGI(TAG, "ENC_CHANGE: status=%d encrypted=%u authenticated=%u bonded=%u",
                     event->enc_change.status, sec.encrypted, sec.authenticated, sec.bonded);
            if (event->enc_change.status == 0) {
                rc = ble_gattc_disc_all_svcs(g_conn_handle, onSvcDisc, nullptr);
                if (rc) ESP_LOGE(TAG, "service discovery failed: rc=%d", rc);
            } else {
                ble_gap_terminate(g_conn_handle, BLE_ERR_REM_USER_CONN_TERM);
            }
            return 0;
        }

        case BLE_GAP_EVENT_PARING_COMPLETE:
            ESP_LOGI(TAG, "PAIRING_COMPLETE: status=%d", event->pairing_complete.status);
            return 0;

        case BLE_GAP_EVENT_PASSKEY_ACTION:
            ESP_LOGW(TAG, "Unexpected passkey action %d", event->passkey.params.action);
            ble_gap_terminate(event->passkey.conn_handle, BLE_ERR_REM_USER_CONN_TERM);
            return 0;

        case BLE_GAP_EVENT_REPEAT_PAIRING:
            // The probe stores no bond. A new pairing replaces the old keys.
            return BLE_HS_EALREADY;

        case BLE_GAP_EVENT_CONN_UPDATE_REQ:
            ESP_LOGI(TAG, "the keyboard asks for connection parameters: itvl=%d-%d latency=%d. Accept.",
                     event->conn_update_req.peer_params->itvl_min, event->conn_update_req.peer_params->itvl_max,
                     event->conn_update_req.peer_params->latency);
            *event->conn_update_req.self_params = *event->conn_update_req.peer_params;
            return 0;

        case BLE_GAP_EVENT_CONN_UPDATE:
            ESP_LOGI(TAG, "CONN_UPDATE: status=%d", event->conn_update.status);
            return 0;

        case BLE_GAP_EVENT_MTU:
            ESP_LOGI(TAG, "MTU: %d", event->mtu.value);
            return 0;

        case BLE_GAP_EVENT_IDENTITY_RESOLVED:
            ESP_LOGI(TAG, "IDENTITY_RESOLVED: peer=%s", addrStr(event->identity_resolved.peer_id_addr).c_str());
            return 0;

        case BLE_GAP_EVENT_SUBSCRIBE:
            ESP_LOGI(TAG, "SUBSCRIBE: attr=%d cur_notify=%u reason=%d", event->subscribe.attr_handle,
                     event->subscribe.cur_notify, event->subscribe.reason);
            if (event->subscribe.cur_notify) {
                ESP_LOGI(TAG, "SUBSCRIBED. TYPE ON THE KEYBOARD NOW. The log shows each report.");
            }
            return 0;

        case BLE_GAP_EVENT_NOTIFY_RX: {
            ++g_reports;
            struct os_mbuf* om = event->notify_rx.om;
            uint16_t len = OS_MBUF_PKTLEN(om);
            uint8_t data[64] = {};
            uint16_t copied = 0;
            ble_hs_mbuf_to_flat(om, data, sizeof data, &copied);
            const int64_t since_ms = (esp_timer_get_time() - g_connect_us) / 1000;
            if (g_reports <= 16 || g_reports % 50 == 0) {
                ESP_LOGI(TAG, "REPORT #%d attr=%d len=%u +%lldms: %s", g_reports, event->notify_rx.attr_handle,
                         len, static_cast<long long>(since_ms), hexStr(data, copied).c_str());
            }
            return 0;
        }

        default:
            return 0;
    }
}

void startScan() {
    if (g_connected || g_connecting) {
        return;
    }
    struct ble_gap_disc_params params = {};
    // A scan with a low duty cycle: window 11.25 ms every 80 ms. The reports come spread
    // over time. A scan with a 100 % duty cycle reports every device in the first second;
    // that burst uses all the DMA memory of the SDIO read task (about 16 KB of internal
    // heap is free with the Wi-Fi up), and the task asserts.
    params.itvl = 0x80;
    params.window = 0x12;
    // No duplicate filter in the controller: with the filter, the controller reports the
    // advertisement of a connectable device and drops its scan response. The name and the
    // HID service UUID of a keyboard are in the scan response.
    params.filter_duplicates = 0;
    // Log each packet type of each device one time in each cycle.
    g_seen.clear();
    int rc = ble_gap_disc(g_own_addr_type, kScanCycleMs, &params, gapEvent, nullptr);
    if (rc != 0) {
        if (rc == BLE_HS_EALREADY) {
            return;
        }
        ESP_LOGE(TAG, "scan did not start: rc=%d. Again in 2 s.", rc);
        esp_timer_start_once(g_scan_timer, 2000000);
        return;
    }
    ESP_LOGI(TAG, "SCANNING for %d ms. Hold an MX Mechanical Mini Easy-Switch key for 3 s.",
             kScanCycleMs);
}

void onSync() {
    int rc = ble_hs_util_ensure_addr(0);
    if (rc != 0) {
        ESP_LOGE(TAG, "GATE FAILED: the controller gave no address. ble_hs_util_ensure_addr rc=%d", rc);
        return;
    }
    rc = ble_hs_id_infer_auto(0, &g_own_addr_type);
    if (rc != 0) {
        ESP_LOGE(TAG, "GATE FAILED: ble_hs_id_infer_auto rc=%d", rc);
        return;
    }
    ble_addr_t addr = {};
    addr.type = g_own_addr_type;
    rc = ble_hs_id_copy_addr(g_own_addr_type, addr.val, nullptr);
    ESP_LOGI(TAG, "GATE PASSED: HCI SYNC OK. The C6 controller answered. Own address %s",
             rc == 0 ? addrStr(addr).c_str() : "(unknown)");
    logHeap("after the sync");
    startScan();
}

void onReset(int reason) {
    ESP_LOGW(TAG, "host reset: reason=%d", reason);
    g_connected = false;
}

void hostTask(void* param) {
    nimble_port_run();
    nimble_port_freertos_deinit();
    vTaskDelete(nullptr);
}

}  // namespace

void probeInit(void*) {
    ESP_LOGI(TAG, "probe: init now. The Wi-Fi of the app is up (TEST ONLY, docs/plans/ble-keyboard.md Phase 0)");
    logHeap("before nimble_port_init");
    esp_err_t rc = nimble_port_init();
    if (rc != 0) {
        ESP_LOGE(TAG, "GATE FAILED: nimble_port_init: %s", esp_err_to_name(rc));
        return;
    }
    ble_hs_cfg.sync_cb = onSync;
    ble_hs_cfg.reset_cb = onReset;
    // The probe leaves no bond on the device.
    ble_hs_cfg.sm_bonding = 0;
    ble_hs_cfg.sm_mitm = 0;
    ble_hs_cfg.sm_sc = 1;
    ble_hs_cfg.sm_io_cap = BLE_SM_IO_CAP_NO_IO;
    ble_hs_cfg.sm_our_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
    ble_hs_cfg.sm_their_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
    ble_store_config_init();
    logHeap("after nimble_port_init");

    esp_timer_create_args_t args = {};
    args.callback = onSessionEnd;
    args.name = "ble_probe_session";
    esp_timer_create(&args, &g_session_timer);
    args.callback = scanAgain;
    args.name = "ble_probe_scan";
    esp_timer_create(&args, &g_scan_timer);
    args.callback = onHeapTimer;
    args.name = "ble_probe_heap";
    esp_timer_handle_t heap_timer = nullptr;
    esp_timer_create(&args, &heap_timer);
    esp_timer_start_periodic(heap_timer, 30 * 1000 * 1000);

    nimble_port_freertos_init(hostTask);
}

// TEST ONLY: the Wi-Fi of the app initializes at about 6 s after the boot. With the BLE
// host up before that, the Wi-Fi init RPC to the C6 times out and the P4 restarts. The
// probe starts after the Wi-Fi is up.
constexpr int64_t kProbeStartDelayUs = 25 * 1000 * 1000;

void ble_probe_start() {
    ESP_LOGI(TAG, "probe: the BLE init starts in %lld s, after the Wi-Fi init (TEST ONLY)",
             static_cast<long long>(kProbeStartDelayUs / 1000000));
    esp_timer_create_args_t args = {};
    args.callback = probeInit;
    args.name = "ble_probe_start";
    esp_timer_handle_t timer = nullptr;
    esp_timer_create(&args, &timer);
    esp_timer_start_once(timer, kProbeStartDelayUs);
}
