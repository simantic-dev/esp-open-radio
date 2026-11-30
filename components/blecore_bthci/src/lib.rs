// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 The esp-open-radio contributors
//! bt-hci [`Transport`] over blecore, so a Rust host (TrouBLE) runs on the open controller in an ESP-IDF app.
//!
//! Also the platform glue such a host needs inside a FreeRTOS task: an embassy-time driver on `esp_timer`,
//! a `critical-section` implementation and [`run`], a polling executor that sleeps until the controller
//! queues a packet or the next tick.
#![no_std]

use core::future::Future;
use core::pin::pin;
use core::task::{Context, Poll, Waker};

use bt_hci::transport::{PacketKind, PacketToController, PacketToHost, Transport, WithIndicator};
use bt_hci::ReadHciError;

extern "C" {
    fn blecore_bthci_init(addr: *const u8) -> i32;
    fn blecore_bthci_read(buf: *mut u8, max: usize) -> i32;
    fn blecore_bthci_write(pkt: *const u8, len: usize) -> u8;
    fn blecore_bthci_wait(ticks: u32);
    fn blecore_bthci_cs_enter();
    fn blecore_bthci_cs_exit();
    fn esp_timer_get_time() -> i64;
}

#[derive(Debug, Clone, Copy, PartialEq)]
pub enum Error {
    /// A packet did not parse or did not fit the buffer.
    Packet,
    /// blecore refused the packet with this HCI status.
    Status(u8),
}

impl core::fmt::Display for Error {
    fn fmt(&self, f: &mut core::fmt::Formatter<'_>) -> core::fmt::Result {
        write!(f, "{:?}", self)
    }
}
impl core::error::Error for Error {}
impl embedded_io::Error for Error {
    fn kind(&self) -> embedded_io::ErrorKind {
        embedded_io::ErrorKind::Other
    }
}
impl<E: embedded_io::Error> From<ReadHciError<E>> for Error {
    fn from(_: ReadHciError<E>) -> Self {
        Error::Packet
    }
}

/// The open controller. Only one exists: [`BlecoreTransport::new`] brings it up.
pub struct BlecoreTransport(());

impl BlecoreTransport {
    /// Bring up blecore with this public address. Call once.
    pub fn new(public_addr: [u8; 6]) -> Result<Self, i32> {
        match unsafe { blecore_bthci_init(public_addr.as_ptr()) } {
            0 => Ok(Self(())),
            e => Err(e),
        }
    }
}

impl embedded_io::ErrorType for BlecoreTransport {
    type Error = Error;
}

impl Transport for BlecoreTransport {
    async fn read<'a, P: PacketToHost<'a>>(&self, rx: &'a mut [u8]) -> Result<P, Error> {
        let mut pkt = [0u8; 260]; // read_hci copies the body out of a reader into `rx`, so the packet lands here first
        let n = core::future::poll_fn(|_| match unsafe { blecore_bthci_read(pkt.as_mut_ptr(), pkt.len()) } {
            0 => Poll::Pending, // `run` polls again after the next packet or tick
            n => Poll::Ready(n),
        })
        .await;
        if n < 0 {
            return Err(Error::Packet);
        }
        let mut reader = &pkt[..n as usize];
        let kind = PacketKind::read(&mut reader)?;
        Ok(P::read_hci(kind, &mut reader, rx)?)
    }

    async fn write<P: PacketToController>(&self, tx: &P) -> Result<(), Error> {
        let mut buf = [0u8; 260];
        let pkt = WithIndicator::new(tx);
        let len = pkt.size();
        pkt.write_hci(&mut buf[..]).map_err(|_| Error::Packet)?;
        core::future::poll_fn(|_| match unsafe { blecore_bthci_write(buf.as_ptr(), len) } {
            0 => Poll::Ready(Ok(())),
            0x0c => Poll::Pending, // ACL TX buffer busy: retry after the next packet or tick
            s => Poll::Ready(Err(Error::Status(s))),
        })
        .await
    }
}

/// Run `fut` to completion on the calling FreeRTOS task. Between polls the task blocks until blecore queues
/// a packet or one tick passes, so timers resolve to the FreeRTOS tick (1 ms at CONFIG_FREERTOS_HZ=1000).
pub fn run<F: Future>(fut: F) -> F::Output {
    let mut fut = pin!(fut);
    let mut cx = Context::from_waker(Waker::noop());
    loop {
        if let Poll::Ready(v) = fut.as_mut().poll(&mut cx) {
            return v;
        }
        unsafe { blecore_bthci_wait(1) };
    }
}

struct EspTimer;
impl embassy_time_driver::Driver for EspTimer {
    fn now(&self) -> u64 {
        unsafe { esp_timer_get_time() as u64 }
    }
    fn schedule_wake(&self, _at: u64, _waker: &Waker) {} // `run` polls every tick
}
embassy_time_driver::time_driver_impl!(static DRIVER: EspTimer = EspTimer);

struct FreeRtosCs;
critical_section::set_impl!(FreeRtosCs);
unsafe impl critical_section::Impl for FreeRtosCs {
    unsafe fn acquire() {
        blecore_bthci_cs_enter()
    }
    unsafe fn release(_: ()) {
        blecore_bthci_cs_exit()
    }
}
