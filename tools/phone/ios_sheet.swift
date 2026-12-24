// SPDX-License-Identifier: MIT
// Copyright 2026 The esp-open-radio contributors
// The phone test sheet (docs/test-matrix.md) run through iOS CoreBluetooth inside the iOS Simulator.
// Built and started by tools/phone/run.sh ios; prints one "STEP Pn PASS|FAIL detail" line per step.
import CoreBluetooth
import Foundation

let NAME = "OPENBLE-NIMBLE"
let SVC = CBUUID(string: "6f70656e-626c-6500-0000-000000000001")
let CHR2 = CBUUID(string: "6f70656e-626c-6500-0000-000000000002")
let CHR3 = CBUUID(string: "6f70656e-626c-6500-0000-000000000003")
let HELLO = "hello from the open controller"

final class Phone: NSObject, CBCentralManagerDelegate, CBPeripheralDelegate {
    let q = DispatchQueue(label: "phone")
    let ev = DispatchSemaphore(value: 0)   // one signal per delegate callback a step waits for
    var central: CBCentralManager!
    var dut: CBPeripheral?
    var rssi = [Int]()
    var chr2: CBCharacteristic?, chr3: CBCharacteristic?
    var value: Data?, error: Error?
    var connected = false, notifications = 0, counting = false

    override init() { super.init(); central = CBCentralManager(delegate: self, queue: q) }
    func wait(_ s: Double) -> Bool { ev.wait(timeout: .now() + s) == .success }

    func centralManagerDidUpdateState(_ c: CBCentralManager) { if c.state == .poweredOn { ev.signal() } }
    func centralManager(_ c: CBCentralManager, didDiscover p: CBPeripheral, advertisementData a: [String: Any], rssi r: NSNumber) {
        guard (a[CBAdvertisementDataLocalNameKey] as? String ?? p.name) == NAME else { return }
        dut = p; rssi.append(r.intValue); ev.signal()
    }
    func centralManager(_ c: CBCentralManager, didConnect p: CBPeripheral) { connected = true; ev.signal() }
    func centralManager(_ c: CBCentralManager, didFailToConnect p: CBPeripheral, error e: Error?) { error = e; ev.signal() }
    func centralManager(_ c: CBCentralManager, didDisconnectPeripheral p: CBPeripheral, error e: Error?) { connected = false; ev.signal() }
    func peripheral(_ p: CBPeripheral, didDiscoverServices e: Error?) { ev.signal() }
    func peripheral(_ p: CBPeripheral, didDiscoverCharacteristicsFor s: CBService, error e: Error?) { ev.signal() }
    func peripheral(_ p: CBPeripheral, didUpdateNotificationStateFor c: CBCharacteristic, error e: Error?) { error = e; ev.signal() }
    func peripheral(_ p: CBPeripheral, didWriteValueFor c: CBCharacteristic, error e: Error?) { error = e; ev.signal() }
    func peripheral(_ p: CBPeripheral, didUpdateValueFor c: CBCharacteristic, error e: Error?) {
        if c.uuid == CHR3 && counting { notifications += 1; return }
        value = c.value; error = e; ev.signal()
    }

    // connect, discover the test service, keep its two characteristics
    func link() -> Bool {
        guard let p = dut else { return false }
        p.delegate = self; central.connect(p)
        guard wait(20), connected else { return false }
        p.discoverServices([SVC]); guard wait(10), let s = p.services?.first else { return false }
        p.discoverCharacteristics(nil, for: s); guard wait(10) else { return false }
        chr2 = s.characteristics?.first { $0.uuid == CHR2 }; chr3 = s.characteristics?.first { $0.uuid == CHR3 }
        return chr2 != nil && chr3 != nil
    }
    func read() -> Bool {
        guard let p = dut, let c = chr2, connected else { return false }
        value = nil; p.readValue(for: c)
        return wait(10) && error == nil && value.flatMap { String(data: $0, encoding: .utf8) } == HELLO
    }
    func unlink() -> Bool { guard let p = dut else { return false }; central.cancelPeripheralConnection(p); return wait(10) && !connected }
}

func step(_ n: String, _ ok: Bool, _ detail: String) { print("STEP \(n) \(ok ? "PASS" : "FAIL") \(detail)"); fflush(stdout) }
let idle = Double(ProcessInfo.processInfo.environment["PHONE_IDLE_S"] ?? "") ?? 120   // P6's idle time
let ph = Phone()
guard ph.wait(10) else { step("P1", false, "Bluetooth never powered on: is the ImpossiBLE provider running?"); exit(1) }

ph.central.scanForPeripherals(withServices: nil, options: [CBCentralManagerScanOptionAllowDuplicatesKey: true])
var seen = 0; while seen < 5 && ph.wait(10) { seen += 1 }
ph.central.stopScan()
step("P1", seen == 5, "\(NAME) seen \(seen) times, RSSI \(ph.rssi)")
guard seen > 0 else { exit(1) }

var ok = ph.link(); if ok { Thread.sleep(forTimeInterval: 30) }
step("P2", ok && ph.connected, "connected after 30 s: \(ph.connected)")

var good = 0; for _ in 0..<20 { if ph.read() { good += 1 } }
step("P3", good == 20, "\(good) of 20 reads")

if let p = ph.dut, let c = ph.chr3 {
    p.setNotifyValue(true, for: c); ok = ph.wait(10) && ph.error == nil
    p.writeValue(Data([1, 2, 3]), for: c, type: .withResponse); ok = ph.wait(10) && ph.error == nil && ok
    step("P4", ok && c.isNotifying && ph.connected, "subscribed \(c.isNotifying), write acknowledged \(ok)")
} else { step("P4", false, "no characteristic ...0003") }

good = 0; for _ in 0..<10 { if ph.unlink() && ph.link() && ph.read() { good += 1 } }
step("P5", good == 10, "\(good) of 10 reconnect and read")

ok = ph.read(); Thread.sleep(forTimeInterval: idle); let again = ph.read()
step("P6", ok && again && ph.connected, "read, idle \(Int(idle)) s, read: \(ok) \(again)")

if let p = ph.dut, let c = ph.chr3 {
    p.setNotifyValue(true, for: c); _ = ph.wait(10)
    ph.q.sync { ph.counting = true; ph.notifications = 0 }
    p.writeValue(Data([0x4E, 0xE8, 0x03, 0x14, 0x00]), for: c, type: .withResponse); _ = ph.wait(10)
    let end = Date().addingTimeInterval(120)
    while ph.q.sync(execute: { ph.notifications }) < 1000 && Date() < end { Thread.sleep(forTimeInterval: 0.2) }
    let n = ph.q.sync { ph.notifications }
    ph.q.sync { ph.counting = false }
    step("P13", n == 1000 && ph.connected, "\(n) of 1000 notifications")
} else { step("P13", false, "no characteristic ...0003") }
_ = ph.unlink()
exit(0)
