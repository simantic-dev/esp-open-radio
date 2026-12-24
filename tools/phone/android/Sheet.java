// SPDX-License-Identifier: MIT
// Copyright 2026 The esp-open-radio contributors
// The phone test sheet (docs/test-matrix.md) run through Android's Bluetooth API (BluetoothGatt), as an instrumentation
// with no screen. Built, installed and started by tools/phone/run.sh android; prints one "STEP Pn PASS|FAIL detail" line per step.
package openradio.sheet;

import android.app.Instrumentation;
import android.bluetooth.*;
import android.bluetooth.le.*;
import android.os.Bundle;
import java.util.*;
import java.util.concurrent.*;
import java.util.concurrent.atomic.AtomicInteger;

public class Sheet extends Instrumentation {
    static final String NAME = "OPENBLE-NIMBLE", HELLO = "hello from the open controller";
    static final UUID SVC = UUID.fromString("6f70656e-626c-6500-0000-000000000001");
    static final UUID CHR2 = UUID.fromString("6f70656e-626c-6500-0000-000000000002");
    static final UUID CHR3 = UUID.fromString("6f70656e-626c-6500-0000-000000000003");
    static final UUID CCCD = UUID.fromString("00002902-0000-1000-8000-00805f9b34fb");

    final BlockingQueue<Object[]> events = new LinkedBlockingQueue<>();   // {kind, status, value}
    final AtomicInteger notifications = new AtomicInteger();
    Bundle args;
    BluetoothDevice dut;
    BluetoothGatt gatt;
    BluetoothGattCharacteristic chr2, chr3;
    volatile boolean connected;

    final BluetoothGattCallback cb = new BluetoothGattCallback() {
        @Override public void onConnectionStateChange(BluetoothGatt g, int status, int state) {
            connected = state == BluetoothProfile.STATE_CONNECTED; events.add(new Object[] {"conn", status, null}); }
        @Override public void onServicesDiscovered(BluetoothGatt g, int status) { events.add(new Object[] {"disc", status, null}); }
        @Override public void onCharacteristicRead(BluetoothGatt g, BluetoothGattCharacteristic c, byte[] v, int status) { events.add(new Object[] {"read", status, v}); }
        @Override public void onCharacteristicWrite(BluetoothGatt g, BluetoothGattCharacteristic c, int status) { events.add(new Object[] {"write", status, null}); }
        @Override public void onDescriptorWrite(BluetoothGatt g, BluetoothGattDescriptor d, int status) { events.add(new Object[] {"desc", status, null}); }
        @Override public void onCharacteristicChanged(BluetoothGatt g, BluetoothGattCharacteristic c, byte[] v) { notifications.incrementAndGet(); }
    };

    @Override public void onCreate(Bundle a) { args = a; start(); }

    void out(String line) { Bundle b = new Bundle(); b.putString(REPORT_KEY_STREAMRESULT, line + "\n"); sendStatus(0, b); }
    void step(String n, boolean ok, String detail) { out("STEP " + n + (ok ? " PASS " : " FAIL ") + detail); }

    /** The next event of this kind within `s` seconds and with status 0, dropping other kinds; null otherwise. */
    Object[] await(String kind, int s) throws InterruptedException {
        long end = System.currentTimeMillis() + s * 1000L;
        for (;;) {
            Object[] e = events.poll(Math.max(1, end - System.currentTimeMillis()), TimeUnit.MILLISECONDS);
            if (e == null) return null;
            if (e[0].equals(kind)) return (int) e[1] == 0 ? e : null;
        }
    }

    boolean link() throws InterruptedException {
        events.clear();
        gatt = dut.connectGatt(getContext(), false, cb, BluetoothDevice.TRANSPORT_LE);
        if (await("conn", 20) == null || !connected) return false;
        gatt.discoverServices();
        if (await("disc", 20) == null) return false;
        BluetoothGattService s = gatt.getService(SVC);
        if (s == null) return false;
        chr2 = s.getCharacteristic(CHR2); chr3 = s.getCharacteristic(CHR3);
        return chr2 != null && chr3 != null;
    }
    boolean read() throws InterruptedException {
        if (!connected || !gatt.readCharacteristic(chr2)) return false;
        Object[] e = await("read", 10);
        return e != null && HELLO.equals(new String((byte[]) e[2]));
    }
    boolean unlink() throws InterruptedException {
        gatt.disconnect();
        boolean ok = await("conn", 10) != null && !connected;
        gatt.close();
        Thread.sleep(4000);   // Android holds the radio link about 2 s after the last client leaves and reuses it for a reconnect
        return ok;
    }
    boolean subscribe() throws InterruptedException {
        gatt.setCharacteristicNotification(chr3, true);   // local only: the CCCD write is what the image sees
        return gatt.writeDescriptor(chr3.getDescriptor(CCCD), BluetoothGattDescriptor.ENABLE_NOTIFICATION_VALUE) == BluetoothStatusCodes.SUCCESS
                && await("desc", 10) != null;
    }
    boolean write(byte[] v) throws InterruptedException {
        return gatt.writeCharacteristic(chr3, v, BluetoothGattCharacteristic.WRITE_TYPE_DEFAULT) == BluetoothStatusCodes.SUCCESS
                && await("write", 10) != null;
    }

    @Override public void onStart() {
        try { sheet(); } catch (Throwable t) { out("ABORT " + t); }
        if (gatt != null) gatt.close();
        finish(0, new Bundle());
    }

    void sheet() throws Exception {
        long idle = Long.parseLong(args.getString("idle", "120"));
        BluetoothLeScanner scanner = getContext().getSystemService(BluetoothManager.class).getAdapter().getBluetoothLeScanner();
        List<Integer> rssi = Collections.synchronizedList(new ArrayList<>());
        ScanCallback scan = new ScanCallback() {
            @Override public void onScanResult(int type, ScanResult r) { dut = r.getDevice(); rssi.add(r.getRssi()); }
        };
        scanner.startScan(List.of(new ScanFilter.Builder().setDeviceName(NAME).build()),
                new ScanSettings.Builder().setScanMode(ScanSettings.SCAN_MODE_LOW_LATENCY).build(), scan);
        for (int i = 0; i < 100 && rssi.size() < 5; i++) Thread.sleep(200);
        scanner.stopScan(scan);
        step("P1", rssi.size() >= 5, NAME + " seen " + rssi.size() + " times, RSSI " + rssi);
        if (dut == null) return;

        boolean ok = link();
        if (ok) Thread.sleep(30000);
        step("P2", ok && connected, "connected after 30 s: " + connected);

        int good = 0;
        for (int i = 0; i < 20; i++) if (read()) good++;
        step("P3", good == 20, good + " of 20 reads");

        ok = connected && subscribe() && write(new byte[] {1, 2, 3});
        step("P4", ok && connected, "subscribed and write acknowledged: " + ok);

        good = 0;
        for (int i = 0; i < 10; i++) if (unlink() && link() && read()) good++;
        step("P5", good == 10, good + " of 10 reconnect and read");

        ok = read(); Thread.sleep(idle * 1000); boolean again = read();
        step("P6", ok && again && connected, "read, idle " + idle + " s, read: " + ok + " " + again);

        ok = connected && subscribe();
        notifications.set(0);
        ok = ok && write(new byte[] {0x4E, (byte) 0xE8, 0x03, 0x14, 0x00});
        for (int i = 0; i < 600 && notifications.get() < 1000; i++) Thread.sleep(200);
        step("P13", ok && notifications.get() == 1000 && connected, notifications.get() + " of 1000 notifications");
        unlink();
    }
}
