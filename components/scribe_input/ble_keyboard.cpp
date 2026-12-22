// The UI owns start/stop. NimBLE serializes discovery, security, GATT and key repeat
// on its host task. Only snapshots and small commands cross the task boundary.
#include "ble_keyboard.h"
#include "ble_hid.h"
#if CONFIG_BT_NIMBLE_ENABLED && !CONFIG_SCRIBE_BLE_PROBE && !CONFIG_SCRIBE_WOKWI_SIM
#include <esp_log.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/semphr.h>
#include <host/ble_gap.h>
#include <host/ble_hs.h>
#include <host/ble_hs_adv.h>
#include <host/ble_hs_mbuf.h>
#include <host/ble_store.h>
#include <host/util/util.h>
#include <nimble/hci_common.h>
#include <nimble/nimble_port.h>
#include <nvs.h>
#include <atomic>
#include <cstring>
#include <cstdio>
#include <algorithm>
extern "C" void ble_store_config_init(void);

// ESP-Hosted 1.4 only supplies ble_transport_ll_init(), which reconfigures
// the shared SDIO link. That link belongs to Wi-Fi and must outlive the host.
// NimBLE releases its own buffers in esp_nimble_deinit after this hook.
extern "C" __attribute__((weak)) void ble_transport_ll_deinit(void) {}

namespace BleKeyboard {
namespace {
constexpr char tag[] = "BLE_KEYBOARD";
constexpr uint16_t none = BLE_HS_CONN_HANDLE_NONE;
constexpr ble_uuid16_t hid = {{BLE_UUID_TYPE_16}, 0x1812};
constexpr int64_t second = 1000000;
struct Command { Action action; int index; unsigned generation; };
struct Peer { ble_addr_t address; char name[33]; };
KeyPipeline keys;
QueueHandle_t snapshots, commands;
SemaphoreHandle_t exited;
nvs_handle_t prefs;
bool initialized, wanted, running;
std::atomic<bool> stopping{false};
Status view;
Peer saved{}, target{};
ble_addr_t addresses[Status::capacity];
BleHid::Handles handles{};
ble_npl_callout timer;
uint16_t link = none;
uint8_t own;
bool selecting, connecting, closing, firstReport;
int64_t deadline, retryAt;
unsigned failures;
int gap(ble_gap_event*, void*);

bool same(const ble_addr_t& a, const ble_addr_t& b) {
    return a.type == b.type && !memcmp(a.val,b.val,6);
}
void publish(State state) {
    view.state = state;
    xQueueOverwrite(snapshots, &view);
}
void releaseKeys() {
    // Release Space too, so a dropped connection cannot leave the HUD latched.
    const uint8_t empty[8] = {};
    keys.ingestReport(empty, sizeof empty, esp_timer_get_time());
    keys.reset();
}
void pruneBonds() {
    ble_addr_t peers[CONFIG_BT_NIMBLE_MAX_BONDS];
    int count = 0;
    if (ble_store_util_bonded_peers(peers, &count, CONFIG_BT_NIMBLE_MAX_BONDS)) return;
    for (int i = 0; i < count; ++i) {
        if (!view.paired || !same(peers[i], saved.address)) ble_gap_unpair(&peers[i]);
    }
}
void reconnect() {
    selecting = false;
    view.count = 0;
    deadline = 0;
    retryAt = view.paired ? esp_timer_get_time() + second * BleHid::retrySeconds(failures) : 0;
    strlcpy(view.name, saved.name, sizeof view.name);
    publish(view.paired ? State::Searching : State::Idle);
}
void disconnect() {
    deadline = retryAt = 0;
    if (ble_gap_disc_active()) ble_gap_disc_cancel();
    if (connecting && ble_gap_conn_cancel() != 0) {
        connecting = false;
    }
    if (link != none && !closing) {
        closing = true;
        releaseKeys();
        if (ble_gap_terminate(link, BLE_ERR_REM_USER_CONN_TERM) != 0) {
            closing = false;
            link = none;
        }
    }
}
void fail(const char* step, int rc, State state = State::Failed) {
    ESP_LOGW(tag, "%s failed (%d)", step, rc);
    disconnect();
    if (selecting) publish(state);
    else {
        ++failures;
        reconnect();
    }
}
bool current(uint16_t conn) {
    return !stopping && !closing && conn == link && view.state == State::Connecting;
}
int subscribed(uint16_t conn, const ble_gatt_error* err, ble_gatt_attr*, void*) {
    if (!current(conn)) return 0;
    if (err->status) { fail("subscribe", err->status); return 0; }
    ble_gap_conn_desc desc{};
    if (ble_gap_conn_find(conn, &desc) || !desc.sec_state.encrypted || !desc.sec_state.bonded) {
        fail("bond", -1);
        return 0;
    }
    if (selecting) {
        target.address = desc.peer_id_addr;
        if (nvs_set_blob(prefs, "peer", &target, sizeof target) || nvs_commit(prefs)) {
            fail("save keyboard", -1);
            return 0;
        }
        saved = target;
        view.paired = true;
        pruneBonds();
    }
    selecting = false;
    deadline = retryAt = failures = 0;
    firstReport = true;
    publish(State::Connected);
    ESP_LOGI(tag, "Encrypted keyboard connected, boot input %u", handles.input);
    return 0;
}
void subscribe() {
    const uint8_t awake = 1;
    if (handles.control) ble_gattc_write_no_rsp_flat(link, handles.control, &awake, 1);
    const uint8_t notify[] = {1,0};
    int rc = ble_gattc_write_flat(link, handles.cccd, notify, sizeof notify, subscribed, nullptr);
    if (rc) fail("start subscription", rc);
}
int modeWritten(uint16_t conn, const ble_gatt_error* err, ble_gatt_attr*, void*) {
    if (current(conn)) {
        if (err->status) fail("boot mode", err->status);
        else subscribe();
    }
    return 0;
}
int descriptor(uint16_t conn, const ble_gatt_error* err, uint16_t, const ble_gatt_dsc* d, void*) {
    if (!current(conn)) return 0;
    if (!err->status && d) {
        if (ble_uuid_u16(&d->uuid.u) == 0x2902) handles.cccd = d->handle;
        return 0;
    }
    if (err->status != BLE_HS_EDONE || !handles.cccd) {
        fail("boot notification descriptor", err->status, State::Unsupported);
        return 0;
    }
    const uint8_t boot = 0;
    if (handles.modeProps & BLE_GATT_CHR_F_WRITE_NO_RSP) {
        int rc = ble_gattc_write_no_rsp_flat(conn, handles.mode, &boot, 1);
        if (rc) fail("boot mode command", rc);
        else subscribe();
    } else {
        int rc = ble_gattc_write_flat(conn, handles.mode, &boot, 1, modeWritten, nullptr);
        if (rc) fail("write boot mode", rc);
    }
    return 0;
}
int characteristic(uint16_t conn, const ble_gatt_error* err, const ble_gatt_chr* ch, void*) {
    if (!current(conn)) return 0;
    if (!err->status && ch) {
        handles.add(ble_uuid_u16(&ch->uuid.u), ch->def_handle, ch->val_handle, ch->properties);
        return 0;
    }
    if (err->status != BLE_HS_EDONE || !handles.usable()) {
        fail("boot keyboard characteristics", err->status, State::Unsupported);
        return 0;
    }
    int rc = ble_gattc_disc_all_dscs(conn, handles.input,
        handles.descriptorEnd(), descriptor, nullptr);
    if (rc) fail("descriptor discovery", rc);
    return 0;
}
int service(uint16_t conn, const ble_gatt_error* err, const ble_gatt_svc* svc, void*) {
    if (!current(conn)) return 0;
    if (!err->status && svc) {
        handles.first = svc->start_handle;
        handles.last = svc->end_handle;
    } else if (err->status == BLE_HS_EDONE && handles.first) {
        int rc = ble_gattc_disc_all_chrs(conn, handles.first, handles.last, characteristic, nullptr);
        if (rc) fail("characteristic discovery", rc);
    } else fail("HID service", err->status, State::Unsupported);
    return 0;
}

void connect(Peer peer, bool manual) {
    selecting = manual;
    retryAt = 0;
    view.count = 0;
    target = peer;
    strlcpy(view.name, target.name, sizeof view.name);
    publish(State::Connecting);
    if (ble_gap_disc_active()) {
        int rc = ble_gap_disc_cancel();
        if (rc) { fail("cancel scan", rc); return; }
    }
    ble_gap_conn_params params{};
    params.scan_itvl = 0x80;
    params.scan_window = 0x20;
    params.itvl_min = 6;
    params.itvl_max = 12;
    params.supervision_timeout = 400;
    int rc = ble_gap_connect(own, &target.address, manual ? 15000 : 8000, &params, gap, nullptr);
    if (rc) { fail("connect", rc); return; }
    connecting = true;
    deadline = esp_timer_get_time() + 25 * second;
}
void found(const ble_gap_disc_desc& adv) {
    ble_hs_adv_fields f{};
    if (ble_hs_adv_parse_fields(&f, adv.data, adv.length_data)) return;
    bool hasHid = false;
    for (int j = 0; j < f.num_uuids16; ++j) hasHid |= f.uuids16[j].value == 0x1812;
    int index = 0;
    while (index < view.count && !same(adv.addr, addresses[index])) ++index;
    bool fresh = index == view.count;
    if (fresh && (index == Status::capacity ||
                  !BleHid::candidate(f.appearance_is_present ? f.appearance : 0, hasHid))) return;
    Device& device = view.devices[index];
    if (fresh) {
        addresses[index] = adv.addr;
        ++view.count;
        device = {};
        snprintf(device.name, sizeof device.name, "HID %02X%02X", adv.addr.val[1], adv.addr.val[0]);
    }
    // Prefer a complete scan response over the shortened advertising name.
    if (f.name && f.name_len && (fresh || f.name_is_complete ||
        !strncmp(device.name, "HID ", 4))) {
        char label[sizeof device.name] = {};
        for (size_t j = 0; j < std::min<size_t>(f.name_len, sizeof label - 1); ++j)
            label[j] = f.name[j] >= 32 && f.name[j] < 127 ? f.name[j] : '?';
        if (strcmp(label, device.name)) {
            strlcpy(device.name, label, sizeof device.name);
            fresh = true;
        }
    }
    if (fresh) {
        ESP_LOGI(tag, "Keyboard candidate %d, RSSI %d", index + 1, adv.rssi);
        device.rssi = adv.rssi;
        publish(State::Scanning);
    }
}
void schedule();
int gap(ble_gap_event* e, void*) {
    if (stopping) return 0;
    int rc;
    switch (e->type) {
    case BLE_GAP_EVENT_DISC:
        if (view.state == State::Scanning) found(e->disc);
        return 0;
    case BLE_GAP_EVENT_DISC_COMPLETE:
        if (view.state == State::Scanning) publish(State::Results);
        break;
    case BLE_GAP_EVENT_CONNECT:
        connecting = false;
        if (view.state != State::Connecting) {
            if (!e->connect.status) ble_gap_terminate(e->connect.conn_handle, BLE_ERR_REM_USER_CONN_TERM);
            break;
        }
        if (e->connect.status) { fail("link", e->connect.status); break; }
        link = e->connect.conn_handle;
        handles = {};
        deadline = esp_timer_get_time() + 20 * second;
        rc = ble_gap_security_initiate(link);
        if (rc && rc != BLE_HS_EALREADY) fail("security", rc);
        break;
    case BLE_GAP_EVENT_ENC_CHANGE: {
        if (!current(e->enc_change.conn_handle)) break;
        ble_gap_conn_desc desc{};
        if (e->enc_change.status || ble_gap_conn_find(link, &desc) ||
            !desc.sec_state.encrypted || (!selecting && !same(desc.peer_id_addr, saved.address))) {
            fail("encryption", e->enc_change.status);
            break;
        }
        rc = ble_gattc_disc_svc_by_uuid(link, &hid.u, service, nullptr);
        if (rc) fail("discover HID", rc);
        break;
    }
    case BLE_GAP_EVENT_REPEAT_PAIRING: {
        if (!selecting) return BLE_GAP_REPEAT_PAIRING_IGNORE;
        ble_gap_conn_desc desc{};
        if (ble_gap_conn_find(link, &desc) || ble_store_util_delete_peer(&desc.peer_id_addr))
            return BLE_GAP_REPEAT_PAIRING_IGNORE;
        return BLE_GAP_REPEAT_PAIRING_RETRY;
    }
    case BLE_GAP_EVENT_CONN_UPDATE_REQ:
        *e->conn_update_req.self_params = *e->conn_update_req.peer_params;
        return 0;
    case BLE_GAP_EVENT_NOTIFY_RX: {
        if (!BleHid::acceptReport(view.state == State::Connected && !closing, link, handles.input,
                                  e->notify_rx.conn_handle, e->notify_rx.attr_handle,
                                  OS_MBUF_PKTLEN(e->notify_rx.om))) return 0;
        if (firstReport) {
            firstReport = false;
            ESP_LOGI(tag, "First keyboard report received");
        }
        uint8_t report[8];
        if (!os_mbuf_copydata(e->notify_rx.om, 0, sizeof report, report))
            keys.ingestReport(report, sizeof report, esp_timer_get_time());
        break;
    }
    case BLE_GAP_EVENT_DISCONNECT:
        if (e->disconnect.conn.conn_handle != link) break;
        link = none;
        releaseKeys();
        if (!closing) {
            if (selecting) fail("pairing", e->disconnect.reason);
            else reconnect();
        }
        closing = false;
        break;
    default: return 0;
    }
    schedule();
    return 0;
}
void scan() {
    selecting = true;
    view.count = 0;
    ++view.generation;
    pruneBonds();
    ble_gap_disc_params params{};
    params.itvl = 0x80;
    params.window = 0x12;
    params.filter_duplicates = 0;
    ESP_LOGI(tag, "Starting keyboard scan");
    publish(State::Scanning);
    int rc = ble_gap_disc(own, 30000, &params, gap, nullptr);
    if (rc) fail("scan", rc);
}
void tick(ble_npl_event*) {
    if (stopping) return;
    Command cmd;
    while (xQueuePeek(commands, &cmd, 0)) {
        if (cmd.action == Action::Select) {
            xQueueReceive(commands, &cmd, 0);
            if ((view.state == State::Scanning || view.state == State::Results) &&
                cmd.generation == view.generation && cmd.index >= 0 && cmd.index < view.count) {
                Peer peer{};
                peer.address = addresses[cmd.index];
                strlcpy(peer.name, view.devices[cmd.index].name, sizeof peer.name);
                connect(peer, true);
            }
            continue;
        }
        if (cmd.action == Action::Cancel && !selecting) {
            xQueueReceive(commands, &cmd, 0);
            continue;
        }
        disconnect();
        if (closing || connecting) {
            publish(State::Starting);
            break;
        }
        xQueueReceive(commands, &cmd, 0);
        if (cmd.action == Action::Scan) scan();
        else {
            if (cmd.action == Action::Forget) {
                esp_err_t erased = nvs_erase_key(prefs, "peer");
                if ((erased != ESP_OK && erased != ESP_ERR_NVS_NOT_FOUND) || nvs_commit(prefs)) {
                    publish(State::Unavailable);
                    continue;
                }
                saved = {};
                view.paired = false;
            }
            pruneBonds();
            reconnect();
        }
    }
    const int64_t now = esp_timer_get_time();
    if (deadline && now >= deadline) fail("timeout", BLE_HS_ETIMEOUT);
    if (retryAt && now >= retryAt && !connecting && !closing) connect(saved, false);
    if (view.state == State::Connected) keys.pollRepeat(now);
    schedule();
}
void schedule() {
    if (stopping) return;
    int64_t when = retryAt ? retryAt : deadline;
    int ms = keys.repeatActive() ? 10 : uxQueueMessagesWaiting(commands) ? 50 : 0;
    if (!ms && when) ms = std::max<int64_t>(50, (when - esp_timer_get_time()) / 1000);
    if (ms) ble_npl_callout_reset(&timer, ble_npl_time_ms_to_ticks32(ms));
    else ble_npl_callout_stop(&timer);
}
ble_npl_event commandEvent;
void syncHost() {
    if (stopping) return;
    if (ble_hs_util_ensure_addr(0) || ble_hs_id_infer_auto(0, &own)) {
        publish(State::Unavailable);
        return;
    }
    link = none;
    closing = connecting = false;
    failures = 0;
    if (view.paired) {
        ble_store_key_sec key{};
        ble_store_value_sec material{};
        key.peer_addr = saved.address;
        if (ble_store_read_peer_sec(&key, &material) || !material.ltk_present) {
            // Never silently pair a device that only matches a stale saved address.
            view.paired = false;
            saved = {};
            ESP_LOGW(tag, "Stored keyboard has no bond. Pair again.");
        }
    }
    pruneBonds();
    reconnect();
    schedule();
    ESP_LOGI(tag, "Radio ready, saved keyboard %d", view.paired);
}
void resetHost(int reason) {
    ESP_LOGW(tag, "Host reset %d", reason);
    ble_npl_callout_stop(&timer);
    releaseKeys();
    publish(State::Starting);
}
void host(void*) {
    nimble_port_run();
    xSemaphoreGive(exited);
    vTaskDelete(nullptr);
}
bool start() {
    if (running) return true;
    if (!initialized) return false;
    stopping = false;
    view.enabled = true;
    publish(State::Starting);
    if (nimble_port_init() != ESP_OK) {
        view.enabled = false;
        publish(State::Unavailable);
        return false;
    }
    ble_hs_cfg.sync_cb = syncHost;
    ble_hs_cfg.reset_cb = resetHost;
    ble_hs_cfg.sm_bonding = 1;
    ble_hs_cfg.sm_mitm = 0;
    ble_hs_cfg.sm_sc = 1;
    ble_hs_cfg.sm_io_cap = BLE_SM_IO_CAP_NO_IO;
    ble_hs_cfg.sm_our_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
    ble_hs_cfg.sm_their_key_dist = ble_hs_cfg.sm_our_key_dist;
    ble_store_config_init();
    xQueueReset(commands);
    ble_npl_event_init(&commandEvent, tick, nullptr);
    ble_npl_callout_init(&timer, nimble_port_get_dflt_eventq(), tick, nullptr);
    running = xTaskCreate(host, "nimble_host", CONFIG_BT_NIMBLE_HOST_TASK_STACK_SIZE,
                          nullptr, 5, nullptr) == pdPASS;
    if (!running) {
        ble_npl_callout_deinit(&timer);
        ble_npl_event_deinit(&commandEvent);
        nimble_port_deinit();
        view.enabled = false;
        publish(State::Unavailable);
    }
    return running;
}
} // namespace

void init(KeyCallback cb, bool radioReady) {
    if (!radioReady || nvs_open("scribe_kbd", NVS_READWRITE, &prefs)) return;
    snapshots = xQueueCreate(1, sizeof(Status));
    commands = xQueueCreate(5, sizeof(Command));
    exited = xSemaphoreCreateBinary();
    if (!commands || !snapshots || !exited) return;
    keys.setCallback(std::move(cb));
    uint8_t on = 0;
    nvs_get_u8(prefs, "enabled", &on);
    wanted = on == 1;
    size_t len = sizeof saved;
    view.paired = nvs_get_blob(prefs, "peer", &saved, &len) == ESP_OK && len == sizeof saved;
    saved.name[sizeof saved.name - 1] = 0;
    initialized = true;
    publish(State::Off);
}
Status status() {
    Status result{};
    if (!initialized || !xQueuePeek(snapshots, &result, 0)) result.state = State::Unavailable;
    return result;
}
bool request(Action action, int index, unsigned generation) {
    Command cmd{action,index,generation};
    if (!running || stopping || !xQueueSend(commands, &cmd, 0)) return false;
    ble_npl_eventq_put(nimble_port_get_dflt_eventq(), &commandEvent);
    return true;
}
void suspend() {
    if (running) {
        stopping = true;
        if (nimble_port_stop() || !xSemaphoreTake(exited, pdMS_TO_TICKS(1000))) {
            stopping = false;
            ESP_LOGE(tag, "Could not stop NimBLE");
            return;
        }
        ble_npl_callout_deinit(&timer);
        ble_npl_event_deinit(&commandEvent);
        nimble_port_deinit();
        running = false;
        releaseKeys();
    }
    if (initialized) {
        view.enabled = false;
        view.count = 0;
        publish(State::Off);
    }
}
void resume() { if (wanted) start(); }
bool enable(bool on) {
    if (!initialized) return false;
    if (on && !start()) return false;
    if (!on) suspend();
    wanted = on;
    return !nvs_set_u8(prefs, "enabled", on) && !nvs_commit(prefs);
}
}
#else
namespace BleKeyboard {
void init(KeyCallback, bool) {}
Status status() { return {}; }
bool request(Action, int, unsigned) { return false; }
bool enable(bool) { return false; }
void suspend() {}
void resume() {}
}
#endif
