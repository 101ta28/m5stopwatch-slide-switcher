#include "BleHidTransport.h"
#include "BondStore.h"
#include <Arduino.h>
#include <esp_timer.h>
#include <nvs_flash.h>
#include <nvs.h>
#include <nimble/nimble_port.h>
#include <nimble/nimble_port_freertos.h>
#include <host/ble_hs.h>
#include <host/ble_sm.h>
#include <host/ble_store.h>
#include <host/util/util.h>
#include <services/gap/ble_svc_gap.h>
#include <services/gatt/ble_svc_gatt.h>
#include <mutex>

#if !CONFIG_BT_NIMBLE_ENABLED || !CONFIG_BT_NIMBLE_NVS_PERSIST
#error C152 requires the NimBLE host with persistent bonding
#endif
extern "C" void ble_store_config_init(void);
extern "C" bool btInUse(void) { return true; }

namespace presenter {
namespace {
constexpr char name[] = "StopWatch Presenter";
constexpr uint16_t noPeer = BLE_HS_CONN_HANDLE_NONE;
std::recursive_mutex mutex;
using Guard = std::lock_guard<std::recursive_mutex>;
Route route;
uint16_t peer = noPeer, reportHandle = 0, bootHandle = 0;
uint32_t advertisingEpoch = 0;
uint8_t addressType = 0, mode = 1, leds = 0;
int batteryLevel = -1;
bool synced = false, inventoryNeeded = true, disconnecting = false, forgetting = false;
bool cleanupCandidate = false, encryptedEvent = false, suspended = false;
bool pendingTxFault = false;
bool subscribed[2]{};
ble_addr_t owner{};
Millis retryAt = 0, nextBondCheck = 0;
Report lastReport{};

Millis monotonic() { return esp_timer_get_time()/1000; }
int readBonds(ble_addr_t& first) {
  ble_addr_t peers[CONFIG_BT_NIMBLE_MAX_BONDS]{};
  int count = 0;
  if (ble_store_util_bonded_peers(peers,&count,CONFIG_BT_NIMBLE_MAX_BONDS)) return -1;
  if (count == 1) first = peers[0];
  return count;
}
bool samePeer(const ble_addr_t& a, const ble_addr_t& b) { return ble_addr_cmp(&a,&b) == 0; }
void fail(LinkError error) {
  route.invalidate();
  route.view.pairUntil = 0;
  route.view.error = error;
  route.view.state = Link::Error;
}
void disconnect(LinkError error) {
  if (!route.view.registered && peer != noPeer) cleanupCandidate = true;
  fail(error);
  if (peer != noPeer) {
    disconnecting = true;
    ble_gap_terminate(peer,BLE_ERR_REM_USER_CONN_TERM);
  }
  retryAt = monotonic()+500;
}
void clearPeer() {
  peer = noPeer;
  lastReport = {};
  mode = 1;
  leds = 0;
  encryptedEvent = suspended = disconnecting = false;
  pendingTxFault = false;
  subscribed[0] = subscribed[1] = false;
  route.invalidate();
}
bool securePeer() {
  ble_gap_conn_desc desc{};
  return peer != noPeer && !disconnecting && route.view.registered &&
         ble_gap_conn_find(peer,&desc) == 0 && desc.sec_state.encrypted &&
         desc.sec_state.bonded && samePeer(desc.peer_id_addr,owner);
}
bool notify(const Report& report) {
  if (!route.canNotify() || suspended || !securePeer()) return false;
  const auto generation = route.view.generation;
  auto* data = ble_hs_mbuf_from_flat(report.data(),report.size());
  if (!data || ble_gatts_notify_custom(peer,mode ? reportHandle : bootHandle,data)) return false;
  if (generation != route.view.generation) return false;
  lastReport = report;
  return true;
}
void changeRoute() {
  route.subscribe(false);
  lastReport = {};
  route.subscribe(subscribed[mode] && !suspended);
  route.setupDeadline = monotonic()+10000;
}

// One keyboard application collection, ID 1. GATT transports the ID in the
// Report Reference descriptor; the characteristic carries exactly eight bytes.
constexpr uint8_t reportMap[] = {
  0x05,0x01, 0x09,0x06, 0xa1,0x01, 0x85,0x01,
  0x05,0x07, 0x19,0xe0, 0x29,0xe7, 0x15,0x00, 0x25,0x01,
  0x75,0x01, 0x95,0x08, 0x81,0x02,
  0x75,0x08, 0x95,0x01, 0x81,0x01,
  0x05,0x08, 0x19,0x01, 0x29,0x05, 0x95,0x05, 0x75,0x01, 0x91,0x02,
  0x95,0x01, 0x75,0x03, 0x91,0x01,
  0x05,0x07, 0x19,0x00, 0x29,0x65, 0x15,0x00, 0x25,0x65,
  0x75,0x08, 0x95,0x06, 0x81,0x00, 0xc0
};
constexpr uint8_t info[] = {0x11,0x01,0,2};
enum Attribute { Map, Info, Input, Output, BootInput, BootOutput, Mode, ControlPoint,
                 InputRef, OutputRef, Battery, Revision };
int append(os_mbuf* buf, const void* data, size_t size) {
  return os_mbuf_append(buf,data,size) ? BLE_ATT_ERR_INSUFFICIENT_RES : 0;
}
int access(uint16_t conn, uint16_t, ble_gatt_access_ctxt* ctx, void* arg) {
  Guard lock(mutex);
  const auto attr = static_cast<Attribute>(reinterpret_cast<uintptr_t>(arg));
  auto* buf = ctx->om;
  if (ctx->op == BLE_GATT_ACCESS_OP_WRITE_CHR) {
    if (conn != peer || disconnecting) return BLE_ATT_ERR_INSUFFICIENT_AUTHOR;
    if (OS_MBUF_PKTLEN(buf) != 1) return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
    uint8_t value = 0;
    if (os_mbuf_copydata(buf,0,1,&value)) return BLE_ATT_ERR_UNLIKELY;
    if (attr == Output || attr == BootOutput) { leds = value; return 0; }
    if (value > 1) return BLE_ATT_ERR_UNLIKELY;
    if (attr == Mode && value != mode) {
      if (lastReport[2]) notify({});
      mode = value;
      changeRoute();
    }
    if (attr == ControlPoint && suspended != (value == 0)) {
      if (lastReport[2]) notify({});
      suspended = value == 0;
      changeRoute();
    }
    return 0;
  }
  switch (attr) {
    case Info: return append(buf,info,sizeof(info));
    case Map: return append(buf,reportMap,sizeof(reportMap));
    case Input: case BootInput: return append(buf,lastReport.data(),lastReport.size());
    case Output: case BootOutput: return append(buf,&leds,1);
    case Mode: return append(buf,&mode,1);
    case InputRef: case OutputRef: {
      uint8_t ref[] = {1,static_cast<uint8_t>(attr == InputRef ? 1 : 2)};
      return append(buf,ref,2);
    }
    case Battery: {
      if (batteryLevel < 0 || batteryLevel > 100) return BLE_ATT_ERR_UNLIKELY;
      uint8_t value = batteryLevel;
      return append(buf,&value,1);
    }
    case Revision: return append(buf,"1.3",3);
    default: return BLE_ATT_ERR_UNLIKELY;
  }
}
constexpr ble_uuid16_t uuid(uint16_t n) { return {{BLE_UUID_TYPE_16},n}; }
constexpr auto hidId=uuid(0x1812), basId=uuid(0x180f), disId=uuid(0x180a),
  mapId=uuid(0x2a4b), infoId=uuid(0x2a4a), cpId=uuid(0x2a4c), modeId=uuid(0x2a4e),
  reportId=uuid(0x2a4d), refId=uuid(0x2908), bootInId=uuid(0x2a22), bootOutId=uuid(0x2a32),
  batteryId=uuid(0x2a19), revisionId=uuid(0x2a26);
void* id(Attribute attr) { return reinterpret_cast<void*>(static_cast<uintptr_t>(attr)); }
ble_gatt_dsc_def inputRef[] = {{&refId.u,BLE_ATT_F_READ,0,access,id(InputRef)},{}};
ble_gatt_dsc_def outputRef[] = {{&refId.u,BLE_ATT_F_READ,0,access,id(OutputRef)},{}};
ble_gatt_chr_def chr(const ble_uuid16_t& u, Attribute attr, ble_gatt_chr_flags flags,
                     uint16_t* handle=nullptr, ble_gatt_dsc_def* descriptors=nullptr) {
  ble_gatt_chr_def result{};
  result.uuid = &u.u;
  result.access_cb = access;
  result.arg = id(attr);
  result.flags = flags;
  result.val_handle = handle;
  result.descriptors = descriptors;
  return result;
}
constexpr auto read = BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_READ_ENC;
constexpr auto writeNR = BLE_GATT_CHR_F_WRITE_NO_RSP | BLE_GATT_CHR_F_WRITE_ENC;
ble_gatt_chr_def hidChars[] = {
  chr(infoId,Info,read), chr(mapId,Map,read), chr(cpId,ControlPoint,writeNR),
  chr(modeId,Mode,read|writeNR), chr(reportId,Input,read|BLE_GATT_CHR_F_NOTIFY,&reportHandle,inputRef),
  chr(reportId,Output,read|writeNR|BLE_GATT_CHR_F_WRITE,nullptr,outputRef),
  chr(bootInId,BootInput,read|BLE_GATT_CHR_F_NOTIFY,&bootHandle),
  chr(bootOutId,BootOutput,read|writeNR|BLE_GATT_CHR_F_WRITE), {}
};
ble_gatt_chr_def batteryChars[] = {chr(batteryId,Battery,BLE_GATT_CHR_F_READ),{}};
ble_gatt_chr_def deviceChars[] = {chr(revisionId,Revision,BLE_GATT_CHR_F_READ),{}};
ble_gatt_svc_def services[] = {
  {BLE_GATT_SVC_TYPE_PRIMARY,&hidId.u,nullptr,hidChars},
  {BLE_GATT_SVC_TYPE_PRIMARY,&basId.u,nullptr,batteryChars},
  {BLE_GATT_SVC_TYPE_PRIMARY,&disId.u,nullptr,deviceChars},{}
};

int gapEvent(ble_gap_event* event, void* arg) {
  Guard lock(mutex);
  if (reinterpret_cast<uintptr_t>(arg) != advertisingEpoch) {
    if (event->type == BLE_GAP_EVENT_CONNECT && !event->connect.status)
      ble_gap_terminate(event->connect.conn_handle,BLE_ERR_REM_USER_CONN_TERM);
    return event->type == BLE_GAP_EVENT_REPEAT_PAIRING ? BLE_GAP_REPEAT_PAIRING_IGNORE : 0;
  }
  const Millis now = monotonic();
  switch (event->type) {
    case BLE_GAP_EVENT_CONNECT: {
      if (event->connect.status) { retryAt = now+500; break; }
      ble_gap_conn_desc desc{};
      const uint16_t handle = event->connect.conn_handle;
      if (peer != noPeer || ble_gap_conn_find(handle,&desc) ||
          !route.peerAllowed(samePeer(desc.peer_id_addr,owner),now)) {
        ble_gap_terminate(handle,BLE_ERR_REM_USER_CONN_TERM);
        break;
      }
      peer = handle;
      route.open(route.view.registered,now);
      const int result = ble_gap_security_initiate(peer);
      if (result && result != BLE_HS_EALREADY) disconnect(LinkError::Auth);
      break;
    }
    case BLE_GAP_EVENT_ENC_CHANGE: {
      if (event->enc_change.conn_handle != peer || disconnecting) break;
      ble_gap_conn_desc desc{};
      if (event->enc_change.status || ble_gap_conn_find(peer,&desc) || !desc.sec_state.encrypted ||
          !route.peerAllowed(samePeer(owner,desc.peer_id_addr),now)) disconnect(LinkError::Auth);
      else { encryptedEvent = true; nextBondCheck = 0; }
      break;
    }
    case BLE_GAP_EVENT_SUBSCRIBE:
      if (event->subscribe.conn_handle == peer && !disconnecting) {
        const auto h = event->subscribe.attr_handle;
        if (h != reportHandle && h != bootHandle) break;
        const int index = h == reportHandle ? 1 : 0;
        subscribed[index] = event->subscribe.cur_notify;
        if (index == mode) {
          route.subscribe(subscribed[index] && !suspended);
          if (!subscribed[index]) { route.setupDeadline = now+10000; lastReport = {}; }
        }
      }
      break;
    case BLE_GAP_EVENT_NOTIFY_TX:
      if (event->notify_tx.conn_handle == peer && event->notify_tx.status && !disconnecting &&
          (event->notify_tx.attr_handle == reportHandle || event->notify_tx.attr_handle == bootHandle)) {
        ++route.view.generation;
        route.view.state = Link::Error;
        route.view.error = LinkError::Send;
        pendingTxFault = true;
      }
      break;
    case BLE_GAP_EVENT_REPEAT_PAIRING:
      if (event->repeat_pairing.conn_handle == peer) disconnect(LinkError::Auth);
      return BLE_GAP_REPEAT_PAIRING_IGNORE;
    case BLE_GAP_EVENT_PASSKEY_ACTION:
      // NoInputNoOutput permits Just Works. Never auto-confirm a comparison.
      if (event->passkey.conn_handle == peer && event->passkey.params.action != BLE_SM_IOACT_NONE)
        disconnect(LinkError::Auth);
      break;
    case BLE_GAP_EVENT_DISCONNECT:
      if (event->disconnect.conn.conn_handle == peer) {
        if (!route.view.registered) cleanupCandidate = true;
        clearPeer();
        retryAt = now+150;
      }
      break;
    default: break;
  }
  return 0;
}
bool advertise(Millis now) {
  ble_hs_adv_fields fields{};
  fields.flags = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP;
  fields.uuids16 = const_cast<ble_uuid16_t*>(&hidId);
  fields.num_uuids16 = 1;
  fields.uuids16_is_complete = 1;
  fields.appearance = 0x03c1;
  fields.appearance_is_present = 1;
  ble_hs_adv_fields scan{};
  scan.name = reinterpret_cast<const uint8_t*>(name);
  scan.name_len = sizeof(name)-1;
  scan.name_is_complete = 1;
  if (ble_gap_adv_set_fields(&fields) || ble_gap_adv_rsp_set_fields(&scan)) return false;
  ble_gap_adv_params params{};
  params.conn_mode = BLE_GAP_CONN_MODE_UND;
  params.disc_mode = BLE_GAP_DISC_MODE_GEN;
  params.itvl_min = 0x50;
  params.itvl_max = 0xa0;
  if (route.view.registered) {
    if (ble_gap_wl_set(&owner,1)) return false;
    params.filter_policy = BLE_HCI_ADV_FILT_CONN;
  }
  int duration = route.view.registered ? BLE_HS_FOREVER : int(route.view.pairUntil-now);
  ++advertisingEpoch;
  return ble_gap_adv_start(addressType,nullptr,duration,&params,gapEvent,
                           reinterpret_cast<void*>(uintptr_t(advertisingEpoch))) == 0;
}
void syncHost() {
  Guard lock(mutex);
  synced = ble_hs_util_ensure_addr(0) == 0 && ble_hs_id_infer_auto(0,&addressType) == 0;
  if (!synced) fail(LinkError::Radio);
  inventoryNeeded = true;
}
void resetHost(int) {
  Guard lock(mutex);
  synced = false;
  ++advertisingEpoch;
  clearPeer();
  fail(LinkError::Radio);
}
void hostTask(void*) { nimble_port_run(); nimble_port_freertos_deinit(); }

// A bond can reach the SDK store before the enrollment deadline is checked.
// This one-byte commit marker prevents an interrupted enrollment from granting
// reconnect permission on the next boot. No address or key is duplicated.
std::optional<bool> committed() {
  nvs_handle_t h;
  uint8_t value = 0;
  auto rc = nvs_open("presenter",NVS_READONLY,&h);
  if (rc == ESP_OK) { rc = nvs_get_u8(h,"enrolled",&value); nvs_close(h); }
  if (rc == ESP_ERR_NVS_NOT_FOUND) return false;
  if (rc != ESP_OK || value > 1) return std::nullopt;
  return value == 1;
}
bool markCommitted(bool value) {
  nvs_handle_t h;
  if (nvs_open("presenter",NVS_READWRITE,&h) != ESP_OK) return false;
  const bool ok = nvs_set_u8(h,"enrolled",value) == ESP_OK && nvs_commit(h) == ESP_OK;
  nvs_close(h);
  return ok && committed() == value;
}
bool removeBond(bool candidate);
bool inventory() {
  const int count = readBonds(owner);
  const auto enrolled = committed();
  if (!enrolled || count < 0 || count > 1) { fail(LinkError::Store); return false; }
  route.view.registered = *enrolled;
  if ((*enrolled && count == 0) || (!*enrolled && count == 1 && !removeBond(true))) {
    fail(LinkError::Store);
    return false;
  }
  route.invalidate();
  return true;
}
// Called only from the main loop after the candidate/owner has disconnected.
bool removeBond(bool candidate) {
  return removeSingleBond<ble_addr_t>(readBonds,
    [&](const ble_addr_t& addr) { return candidate || samePeer(owner,addr); },
    [](const ble_addr_t& addr) { return ble_gap_unpair(&addr) == 0; });
}
}
bool BleHidTransport::begin() {
  if (nvs_flash_init() || nimble_port_init()) { fail(LinkError::Radio); return false; }
  ble_hs_cfg.sync_cb = syncHost;
  ble_hs_cfg.reset_cb = resetHost;
  ble_hs_cfg.sm_io_cap = BLE_HS_IO_NO_INPUT_OUTPUT;
  ble_hs_cfg.sm_bonding = 1;
  ble_hs_cfg.sm_sc = 1;
  ble_hs_cfg.sm_mitm = 0;
  ble_hs_cfg.sm_our_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
  ble_hs_cfg.sm_their_key_dist = ble_hs_cfg.sm_our_key_dist;
  ble_store_config_init();
  ble_svc_gap_init();
  ble_svc_gatt_init();
  if (ble_svc_gap_device_name_set(name) || ble_svc_gap_device_appearance_set(0x03c1) ||
      ble_gatts_count_cfg(services) || ble_gatts_add_svcs(services)) {
    fail(LinkError::Radio); return false;
  }
  nimble_port_freertos_init(hostTask);
  return true;
}
void BleHidTransport::poll(Millis now) {
  Guard lock(mutex);
  if (!synced) return;
  if (inventoryNeeded) {
    inventoryNeeded = false;
    if (!inventory()) return;
  }
  if (route.expired(now)) {
    pair(false,now);
    route.view.error = LinkError::Timeout;
  }
  if (peer == noPeer && (forgetting || cleanupCandidate)) {
    const bool removed = removeBond(cleanupCandidate) && (!forgetting || markCommitted(false));
    forgetting = cleanupCandidate = false;
    if (!removed) { fail(LinkError::Store); return; }
    if (!inventory()) return;
  }
  if (disconnecting) {
    if (now >= retryAt) {
      ble_gap_conn_desc desc{};
      if (ble_gap_conn_find(peer,&desc) == BLE_HS_ENOTCONN) clearPeer();
      else ble_gap_terminate(peer,BLE_ERR_REM_USER_CONN_TERM);
      retryAt = now+500;
    }
    return;
  }
  if (pendingTxFault) {
    pendingTxFault = false;
    notify({});
    disconnect(LinkError::Send);
    return;
  }
  if (peer != noPeer) {
    if (route.view.state == Link::Securing && encryptedEvent && now >= nextBondCheck) {
      nextBondCheck = now+50;
      ble_gap_conn_desc desc{};
      ble_addr_t bonded{};
      int count = readBonds(bonded);
      if (count < 0 || count > 1 || ble_gap_conn_find(peer,&desc) || !desc.sec_state.encrypted) {
        disconnect(LinkError::Auth); return;
      }
      if (count == 1 && desc.sec_state.bonded) {
        if (!samePeer(desc.peer_id_addr,bonded) ||
            !route.peerAllowed(samePeer(owner,bonded),now)) { disconnect(LinkError::Auth); return; }
        if (!route.view.registered && !markCommitted(true)) { disconnect(LinkError::Store); return; }
        owner = bonded;
        route.secure(true,true,true,now);
      }
    }
    if (route.view.state == Link::Initializing && route.canNotify()) {
      if (!route.initialize(notify({}))) disconnect(LinkError::Send);
    } else if (route.view.state != Link::Ready && !suspended && now >= route.setupDeadline &&
               (route.view.registered || !route.view.pairUntil)) disconnect(LinkError::Subscription);
    return;
  }
  if (now < retryAt || route.view.error == LinkError::Store || ble_gap_adv_active()) return;
  if (!route.view.registered && !route.view.pairUntil) return;
  route.view.state = route.view.registered ? Link::Reconnect : Link::Pairing;
  if (!advertise(now)) { fail(LinkError::Radio); retryAt = now+1000; }
}
LinkView BleHidTransport::status() { Guard lock(mutex); return route.view; }
void BleHidTransport::battery(int percent) { Guard lock(mutex); batteryLevel = percent; }
bool BleHidTransport::submit(const Report& r, uint32_t generation) {
  Guard lock(mutex);
  if (route.view.state != Link::Ready || generation != route.view.generation) return false;
  if (notify(r)) return true;
  notify({});
  disconnect(LinkError::Send);
  return false;
}
void BleHidTransport::pair(bool open, Millis now) {
  Guard lock(mutex);
  if (open) {
    if (!synced || route.view.registered || peer != noPeer || forgetting || cleanupCandidate) return;
    if (!inventory() || route.view.registered) return;
    route.startPairing(now);
  } else if (route.view.pairUntil) {
    route.closePairing(LinkError::None);
    ble_gap_adv_stop();
    if (peer != noPeer) disconnect(LinkError::None);
    else { ++advertisingEpoch; route.invalidate(); }
  }
}
void BleHidTransport::forget() {
  Guard lock(mutex);
  if (!synced || !route.view.registered) return;
  ble_gap_adv_stop();
  forgetting = true;
  if (peer != noPeer) { if (route.canNotify()) notify({}); disconnect(LinkError::None); }
  else { ++advertisingEpoch; route.invalidate(); }
  route.view.error = LinkError::None;
}
}
