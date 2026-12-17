//! Reading a pedal's whole 16 MB flash through its stock firmware (V1.1.1), read-only: the user-AMP chunk read
//! (MIDI SysEx 0x58, sub-command 0) takes an offset from a RAM buffer without a bounds check, so offset
//! `target - base` returns 136 bytes from any address (tools/fwread/src/bin/dump.rs is the tool this follows; three
//! units read this way: the Lite, the full Dual Stomp, the Tiny Stomp).
//!
//! The base is the firmware's own buffer and differs per model: 0x20023B2C on the Dual Stomp / Lite build
//! ("master"), 0x200230A8 on the Tiny Stomp's ("jme3"). A wrong base shifts every read by 0xA84, and the very first
//! read of a dump (0x60000000) would land below flash and crash the pedal. So the base is found first by reading
//! the boot image's IVT at 0x60001000: with either candidate the read stays inside flash (0x6000057C..0x60001B04),
//! and only the right one returns the IVT (`D1 00 20 41`, entry 0x60002000).
//!
//! Other stock firmware (the Strich Master Tone's V1.1.0, say) keeps that buffer somewhere else, and guessing it
//! wrong could read below flash. So there the base is searched for instead ([`search`]): every read of the search
//! lands inside flash for any buffer at or above [`SEARCH_FROM`], and the boot image's IVT (once in a whole flash)
//! and the FlexSPI config block's magic at 0x60000000 say where it is. If that firmware doesn't have the read at
//! all, the first read gets no reply and nothing else is sent.
//!
//! The pedal is reached through [`PedalLink`], so the Manager can use the MIDI connection it already has.

use std::time::{Duration, Instant};

use open_stomp::midi::{Cmd, Dir, Msg, frame};
use open_stomp::pack::{pack, unpack};

use crate::dfu::{FLASH_BASE, FLASH_SIZE, LOADER, LOADER_LEN, STAGING, off};
use crate::gate::boot_source;

/// The stock firmware the read was worked out on (its bases are known: [`BASES`]); on any other, [`search`].
pub const STOCK_VERSION: &str = "V1.1.1";
/// The search assumes the buffer is at or above this (the start of DTCM; V1.1.1's are 0x2002xxxx)...
pub const SEARCH_FROM: u32 = 0x2000_0000;
/// ...and below SEARCH_FROM + this (the end of OCRAM): the most it reads is SEARCH_SPAN / 128 chunks.
pub const SEARCH_SPAN: u32 = 0x28_0000;
/// The FlexSPI config block's magic, at 0x60000000 on every one of these pedals.
const FCFB: [u8; 4] = *b"FCFB";
/// (base, what runs it)
pub const BASES: [(u32, &str); 2] = [(0x2002_3B2C, "Dual Stomp / Dual Stomp Lite"), (0x2002_30A8, "Tiny Stomp")];
pub const STEP: u32 = 0x88;
const IVT_AT: u32 = 0x6000_1000;
const IVT: [u8; 8] = [0xD1, 0x00, 0x20, 0x41, 0x00, 0x20, 0x00, 0x60];
const TRIES: u32 = 6;
const WAIT: Duration = Duration::from_millis(500);

/// The pedal over MIDI: send one SysEx message, receive what the pedal sends (any message; others are skipped).
pub trait PedalLink {
    fn send(&mut self, msg: Vec<u8>);
    fn recv(&mut self, timeout: Duration) -> Option<Vec<u8>>;
}

#[derive(Debug)]
pub enum Error {
    /// (No longer returned: other firmware is searched instead.)
    Firmware(String),
    /// Neither base returned the IVT (V1.1.1), or the search found no buffer (other firmware): nothing past the
    /// probe was read.
    UnknownUnit,
    /// No reply for a chunk after every try.
    NoReply { addr: u32 },
    Cancelled,
    /// The read finished but the result fails a sanity check (or a second read of samples differs).
    Bad(String),
}

impl std::fmt::Display for Error {
    fn fmt(&self, f: &mut std::fmt::Formatter) -> std::fmt::Result {
        match self {
            Error::Firmware(v) => write!(f, "the pedal runs firmware {v}: a backup can only be read from stock {STOCK_VERSION}"),
            Error::UnknownUnit => write!(f, "the pedal did not answer as a Dual Stomp, Dual Stomp Lite or Tiny Stomp: not read"),
            Error::NoReply { addr } => write!(f, "no reply from the pedal for {addr:#010x} (USB cable, or another app talking to the pedal?)"),
            Error::Cancelled => write!(f, "cancelled"),
            Error::Bad(why) => write!(f, "the backup failed a check: {why}"),
        }
    }
}

fn request(base: u32, target: u32, end: u32) -> Vec<u8> {
    let offset = target.wrapping_sub(base);
    let mut h = [0u8; 12];
    // status 0, slot 0 (read path only: never erased), sub-command 0 (read)
    h[4..8].copy_from_slice(&offset.to_le_bytes());
    h[8..12].copy_from_slice(&end.wrapping_sub(base).to_le_bytes()); // the host "total": trims the last chunk
    frame(Cmd::UserAmp, Dir::Read, &pack(&h))
}

/// The data of a chunk-read reply for `offset`, if `msg` is one.
fn reply_for(msg: &[u8], offset: u32) -> Option<Vec<u8>> {
    let Msg::Nep { cmd, dir, payload } = Msg::parse(msg) else { return None };
    if cmd != Cmd::UserAmp as u8 || dir != Dir::Reply as u8 {
        return None;
    }
    let raw = unpack(&payload);
    (raw.len() >= 12 && u32::from_le_bytes(raw[4..8].try_into().unwrap()) == offset).then(|| raw[12..].to_vec())
}

/// One chunk: `want` bytes at `target`, retried.
fn chunk(link: &mut dyn PedalLink, base: u32, target: u32, end: u32, want: usize) -> Result<Vec<u8>, Error> {
    let offset = target.wrapping_sub(base);
    for _ in 0..TRIES {
        while link.recv(Duration::ZERO).is_some() {}
        link.send(request(base, target, end));
        let deadline = Instant::now() + WAIT;
        while let Some(left) = deadline.checked_duration_since(Instant::now()) {
            let Some(m) = link.recv(left) else { break };
            if let Some(d) = reply_for(&m, offset)
                && d.len() >= want
            {
                return Ok(d[..want].to_vec());
            }
        }
    }
    Err(Error::NoReply { addr: target })
}

/// Which base this pedal's firmware uses (see the module notes). `firmware`: the version the pedal reported; on
/// one other than [`STOCK_VERSION`] the base is searched for ([`search`]).
pub fn probe(link: &mut dyn PedalLink, firmware: &str) -> Result<(u32, &'static str), Error> {
    if firmware != STOCK_VERSION {
        return search(link).map(|b| (b, "found by search (other stock firmware)"));
    }
    for (base, what) in BASES {
        // (the end is past the chunk, so the reply is whole; both bases keep the read inside flash)
        match chunk(link, base, IVT_AT, IVT_AT + 0x1000, IVT.len()) {
            Ok(d) if d == IVT => return Ok((base, what)),
            Ok(_) => {}
            Err(Error::NoReply { .. }) => {}
            Err(e) => return Err(e),
        }
    }
    Err(Error::UnknownUnit)
}

/// The buffer's base on firmware whose base isn't known: reads that assume the lowest base ([`SEARCH_FROM`]) and
/// step their target down from the IVT 128 bytes at a time. With the real base `B >= SEARCH_FROM` a read meant for
/// `t` returns flash at `t + (B - SEARCH_FROM)`, so the reads walk down from above the IVT and reach it before they
/// could go more than one chunk below it: they all stay inside flash. A chunk holding the IVT gives the base; the
/// FCFB magic at 0x60000000, read with that base (safe: it can only be too low, never too high), confirms it.
pub fn search(link: &mut dyn PedalLink) -> Result<u32, Error> {
    let stride = STEP - IVT.len() as u32;                  // (consecutive chunks overlap by the IVT's length)
    let mut d = 0u32;
    while d <= SEARCH_SPAN + STEP {
        let target = IVT_AT.wrapping_sub(d);
        let got = chunk(link, SEARCH_FROM, target, target.wrapping_add(0x1000), STEP as usize)?;
        if let Some(p) = got.windows(IVT.len()).position(|w| w == IVT).filter(|&p| p as u32 <= d) {
            // flash[IVT_AT] = flash[target + p + delta], delta = base - SEARCH_FROM
            let base = SEARCH_FROM + d - p as u32;
            if chunk(link, base, FLASH_BASE, FLASH_BASE + 0x1000, FCFB.len())? == FCFB {
                return Ok(base);
            }
        }
        d += stride;
    }
    Err(Error::UnknownUnit)
}

/// Read all 16 MB with `base` (from [`probe`]). `progress(done, total)` returns false to cancel. Then a sanity
/// check and a second read of 512 chunks spread over the flash, which must match.
pub fn read_flash(link: &mut dyn PedalLink, base: u32, progress: &mut dyn FnMut(usize, usize) -> bool) -> Result<Vec<u8>, Error> {
    let size = FLASH_SIZE as u32;
    let end = FLASH_BASE + size;
    let total = size.div_ceil(STEP) as usize;
    let mut buf = vec![0u8; FLASH_SIZE];
    for (i, pos) in (0..size).step_by(STEP as usize).enumerate() {
        let want = STEP.min(size - pos) as usize;
        let d = chunk(link, base, FLASH_BASE + pos, end, want)?;
        buf[pos as usize..pos as usize + want].copy_from_slice(&d);
        if (i % 256 == 0 || i + 1 == total) && !progress(i + 1, total) {
            return Err(Error::Cancelled);
        }
    }
    sanity(&buf).map_err(Error::Bad)?;
    // a second look at samples spread over the whole flash (a deterministic sequence; every 64 KB block is hit)
    let mut x: u32 = 0x1234_5678;
    for k in 0..512u32 {
        x = x.wrapping_mul(1_664_525).wrapping_add(1_013_904_223);
        let pos = ((k * 0x8000) + (x % 0x8000)) / STEP * STEP;
        let want = STEP.min(size - pos) as usize;
        let d = chunk(link, base, FLASH_BASE + pos, end, want)?;
        if d != buf[pos as usize..pos as usize + want] {
            return Err(Error::Bad(format!("a second read of {:#010x} differs from the first", FLASH_BASE + pos)));
        }
    }
    Ok(buf)
}

/// What every good backup of these pedals shows: the boot image's IVT, a boot program that names one app slot, and
/// the staged update-loader copy identical to the loader (stock firmware keeps them so).
pub fn sanity(buf: &[u8]) -> Result<(), String> {
    if buf.len() != FLASH_SIZE {
        return Err(format!("{} bytes, not 16 MB", buf.len()));
    }
    if buf[off(IVT_AT)..off(IVT_AT) + 8] != IVT {
        return Err("no boot image (IVT) at 0x60001000".into());
    }
    if boot_source(buf).is_none() {
        return Err("the boot program does not name one app slot".into());
    }
    if buf[off(LOADER)..off(LOADER) + LOADER_LEN] != buf[off(STAGING)..off(STAGING) + LOADER_LEN] {
        return Err("the staged update-loader copy differs from the loader".into());
    }
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::collections::VecDeque;

    /// The stock firmware's chunk read, on a flash image: reads at buffer `base` + offset, like the pedal; a read
    /// below flash "crashes" (recorded).
    struct Pedal {
        flash: Vec<u8>,
        base: u32,
        out: VecDeque<Vec<u8>>,
        crashed: bool,
        sent: usize,
        drop_every: usize,
    }

    impl PedalLink for Pedal {
        fn send(&mut self, msg: Vec<u8>) {
            self.sent += 1;
            let Msg::Nep { payload, .. } = Msg::parse(&msg) else { panic!("not a NEP message") };
            let h = unpack(&payload);
            let offset = u32::from_le_bytes(h[4..8].try_into().unwrap());
            let total = u32::from_le_bytes(h[8..12].try_into().unwrap());
            let addr = self.base.wrapping_add(offset);
            if !(FLASH_BASE..FLASH_BASE + FLASH_SIZE as u32).contains(&addr) {
                self.crashed = true;
                return;
            }
            if self.drop_every != 0 && self.sent.is_multiple_of(self.drop_every) {
                return;
            }
            let n = STEP.min(total - offset) as usize;
            let a = off(addr);
            let mut raw = h[..12].to_vec();
            raw.extend_from_slice(&self.flash[a..(a + n).min(FLASH_SIZE)]);
            self.out.push_back(frame(Cmd::UserAmp, Dir::Reply, &pack(&raw)));
        }
        fn recv(&mut self, _: Duration) -> Option<Vec<u8>> {
            self.out.pop_front()
        }
    }

    fn flash(boot: u32) -> Vec<u8> {
        let mut f: Vec<u8> = (0..FLASH_SIZE).map(|i| (i as u32).wrapping_mul(2_654_435_761).to_le_bytes()[1]).collect();
        f[0x1000 - 0xA84..0x1000 + 0xA84 + 8].fill(0);
        f[0x1000..0x1008].copy_from_slice(&IVT);
        for o in (0x2000..0x10000).step_by(4) {
            let w = u32::from_le_bytes(f[o..o + 4].try_into().unwrap());
            if w == 0x6004_0000 || w == 0x6008_0000 {
                f[o] ^= 1;
            }
        }
        f[0x2000..0x2004].copy_from_slice(&boot.to_le_bytes());
        f[..4].copy_from_slice(&FCFB);
        let l = f[off(LOADER)..off(LOADER) + LOADER_LEN].to_vec();
        f[off(STAGING)..off(STAGING) + LOADER_LEN].copy_from_slice(&l);
        f
    }

    fn pedal(base: u32, boot: u32) -> Pedal {
        Pedal { flash: flash(boot), base, out: VecDeque::new(), crashed: false, sent: 0, drop_every: 0 }
    }

    #[test]
    fn both_models_are_found_and_read_whole_without_reading_below_flash() {
        for ((base, what), boot) in BASES.into_iter().zip([0x6004_0000, 0x6008_0000]) {
            let mut p = pedal(base, boot);
            assert_eq!(probe(&mut p, "V1.1.1").unwrap(), (base, what));
            let got = read_flash(&mut p, base, &mut |_, _| true).unwrap();
            assert!(!p.crashed);
            assert!(got == p.flash, "{what}: the backup differs");
        }
    }

    #[test]
    fn other_firmware_is_searched_without_reading_below_flash() {
        // V1.1.1's bases, one between them, the lowest and highest the search covers, and odd alignments
        for base in [BASES[0].0, BASES[1].0, 0x2002_3000, 0x2002_1235, SEARCH_FROM, SEARCH_FROM + 1, SEARCH_FROM + SEARCH_SPAN - 3, 0x2020_8000] {
            let mut p = pedal(base, 0x6004_0000);
            let (found, _) = probe(&mut p, "V1.1.0").unwrap_or_else(|e| panic!("{base:#x}: {e}"));
            assert_eq!(found, base);
            assert!(!p.crashed, "{base:#x}: read below flash");
            let got = read_flash(&mut p, found, &mut |_, _| true).unwrap();
            assert!(!p.crashed && got == p.flash, "{base:#x}: the backup differs");
        }
    }

    #[test]
    fn the_search_gives_up_safely() {
        // a buffer past the span: the whole sweep reads inside flash, finds nothing, and says so
        let mut p = pedal(SEARCH_FROM + SEARCH_SPAN + 0x1000, 0x6004_0000);
        assert!(matches!(probe(&mut p, "V1.1.0"), Err(Error::UnknownUnit)));
        assert!(!p.crashed);
        assert!(p.sent <= (SEARCH_SPAN / (STEP - 8) + 3) as usize);
    }

    #[test]
    fn firmware_without_the_read_gets_one_request() {
        // nothing answers: the first chunk's tries, then no more
        struct Silent(usize);
        impl PedalLink for Silent {
            fn send(&mut self, _: Vec<u8>) {
                self.0 += 1;
            }
            fn recv(&mut self, _: Duration) -> Option<Vec<u8>> {
                None
            }
        }
        let mut s = Silent(0);
        assert!(matches!(probe(&mut s, "V1.1.0"), Err(Error::NoReply { .. })));
        assert_eq!(s.0, TRIES as usize);
    }

    #[test]
    fn an_unknown_base_is_refused_without_crashing() {
        let mut p = pedal(0x2002_3000, 0x6004_0000);
        assert!(matches!(probe(&mut p, "V1.1.1"), Err(Error::UnknownUnit)));
        assert!(!p.crashed);
    }

    #[test]
    fn lost_replies_are_retried() {
        let mut p = pedal(BASES[0].0, 0x6004_0000);
        p.drop_every = 97;
        let got = read_flash(&mut p, BASES[0].0, &mut |_, _| true).unwrap();
        assert!(got == p.flash);
    }

    #[test]
    fn a_bad_backup_is_refused() {
        let good = flash(0x6004_0000);
        assert!(sanity(&good).is_ok());
        let mut b = good.clone();
        b[off(STAGING) + 5] ^= 1;
        assert!(sanity(&b).is_err());
        let mut b = good.clone();
        b[0x1000] = 0;
        assert!(sanity(&b).is_err());
        assert!(sanity(&good[..1000]).is_err());
    }

    #[test]
    fn cancel_stops_the_read() {
        let mut p = pedal(BASES[0].0, 0x6004_0000);
        let r = read_flash(&mut p, BASES[0].0, &mut |done, _| done < 1000);
        assert!(matches!(r, Err(Error::Cancelled)));
        assert!(p.sent < 2000);
    }
}
