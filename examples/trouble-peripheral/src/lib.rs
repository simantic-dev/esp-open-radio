// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 The esp-open-radio contributors
//! TrouBLE battery-service peripheral (after embassy-rs/trouble examples/apps ble_bas_peripheral) on the open
//! controller. main/main.c calls `trouble_main` from app_main.
#![no_std]

use blecore_bt_hci::BlecoreTransport;
use bt_hci::controller::ExternalController;
use embassy_futures::join::join;
use embassy_futures::select::select;
use trouble_host::prelude::*;

#[gatt_server]
struct Server {
    battery_service: BatteryService,
}

#[gatt_service(uuid = service::BATTERY)]
struct BatteryService {
    #[characteristic(uuid = characteristic::BATTERY_LEVEL, read, notify, value = 10)]
    level: u8,
}

#[no_mangle]
pub extern "C" fn trouble_main(addr: *const [u8; 6]) {
    let Ok(transport) = BlecoreTransport::new(unsafe { *addr }) else { return };
    let controller: ExternalController<_, 4> = ExternalController::new(transport);
    blecore_bt_hci::run(app(controller));
}

async fn app<C: Controller>(controller: C) {
    let mut resources: HostResources<DefaultPacketPool, 1, 2> = HostResources::new();
    let stack = trouble_host::new(controller, &mut resources).build(); // public address: blecore answers Set_Random_Address with 0x11
    let mut runner = stack.runner();
    let mut peripheral = stack.peripheral();
    let server = Server::new_with_config(GapConfig::Peripheral(PeripheralConfig {
        name: "TrouBLE",
        appearance: &appearance::power_device::GENERIC_POWER_DEVICE,
    }))
    .unwrap();
    let _ = join(runner.run(), async {
        loop {
            let Ok(conn) = advertise(&mut peripheral, &server).await else { return };
            select(gatt_events(&conn), notify(&server, &conn)).await;
        }
    })
    .await;
}

async fn advertise<'v, 's, C: Controller>(
    peripheral: &mut Peripheral<'v, C, DefaultPacketPool>,
    server: &'s Server<'v>,
) -> Result<GattConnection<'v, 's, DefaultPacketPool>, BleHostError<C::Error>> {
    let mut adv = [0; 31];
    let len = AdStructure::encode_slice(
        &[
            AdStructure::Flags(LE_GENERAL_DISCOVERABLE | BR_EDR_NOT_SUPPORTED),
            AdStructure::IncompleteServiceUuids16(&[[0x0f, 0x18]]),
            AdStructure::CompleteLocalName(b"TrouBLE"),
        ],
        &mut adv[..],
    )?;
    let advertiser = peripheral
        .advertise(&Default::default(), Advertisement::ConnectableScannableUndirected { adv_data: &adv[..len], scan_data: &[] })
        .await?;
    Ok(advertiser.accept().await?.with_attribute_server(server)?)
}

async fn gatt_events<P: PacketPool>(conn: &GattConnection<'_, '_, P>) {
    loop {
        match conn.next().await {
            GattConnectionEvent::Disconnected { .. } => return,
            GattConnectionEvent::Gatt { event } => {
                if let Ok(reply) = event.accept() {
                    reply.send().await;
                }
            }
            _ => {}
        }
    }
}

async fn notify<P: PacketPool>(server: &Server<'_>, conn: &GattConnection<'_, '_, P>) {
    let mut level: u8 = 0;
    loop {
        level = level.wrapping_add(1) % 101;
        if server.battery_service.level.notify(conn, &level, true).await.is_err() {
            return;
        }
        embassy_time::Timer::after_secs(2).await;
    }
}

#[panic_handler]
fn panic(_: &core::panic::PanicInfo) -> ! {
    extern "C" {
        fn abort() -> !;
    }
    unsafe { abort() }
}
