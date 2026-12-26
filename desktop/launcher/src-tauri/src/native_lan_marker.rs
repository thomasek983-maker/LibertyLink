// SPDX-License-Identifier: GPL-3.0-only
// Exact package byte binding. A marker is not a signature or source-build
// attestation; a fresh same-checkout package is still required.
pub(crate) const VERSION: &str = "LibertyLink-LAN-Bridge/2";
const KEYS: [&str; 6] = ["native", "relay", "dashboard", "payload-version", "payload-checksums", "loader-checksum"];

pub(crate) struct Marker<'a> {
    pub(crate) native: &'a str,
    pub(crate) relay: &'a str,
    pub(crate) dashboard: &'a str,
    pub(crate) payload_version: &'a str,
    pub(crate) payload_checksums: &'a str,
    pub(crate) loader_checksum: &'a str,
}

pub(crate) fn parse(text: &str) -> Option<Marker<'_>> {
    if text.len() > 1024 || !text.is_ascii() { return None; }
    let mut lines = text.lines();
    if lines.next()? != VERSION { return None; }
    let mut values = [""; 6];
    for (i,key) in KEYS.iter().enumerate() {
        let (actual,value) = lines.next()?.split_once('=')?;
        if actual != *key || value.len() != 64 || !value.bytes().all(|c| c.is_ascii_digit() || (b'a'..=b'f').contains(&c)) { return None; }
        values[i] = value;
    }
    if lines.next().is_some() { return None; }
    Some(Marker { native: values[0], relay: values[1], dashboard: values[2], payload_version: values[3], payload_checksums: values[4], loader_checksum: values[5] })
}

#[cfg(test)]
mod tests {
    use super::*;
    fn fixture() -> String { format!("{}\n{}\n", VERSION, KEYS.iter().enumerate().map(|(i,k)| format!("{k}={}", char::from(b'a'+i as u8).to_string().repeat(64))).collect::<Vec<_>>().join("\n")) }
    #[test]
    fn exact_marker_keys_and_hashes() {
        let s=fixture();let p=parse(&s).unwrap();assert_eq!(p.native,"a".repeat(64));assert_eq!(p.relay,"b".repeat(64));assert_eq!(p.dashboard,"c".repeat(64));assert_eq!(p.payload_version,"d".repeat(64));assert_eq!(p.payload_checksums,"e".repeat(64));assert_eq!(p.loader_checksum,"f".repeat(64));
        assert!(parse(&s.replace("\n","\r\n")).is_some());
        for bad in [s.replace("/2","/1"),s.replace("relay=","native="),s.replace("dashboard=","arbitrary="),s.replace(&"a".repeat(64),&"A".repeat(64)),s.replace(&"b".repeat(64),"b"),format!("{s}extra\n"),s.replace("loader-checksum=","../../")] { assert!(parse(&bad).is_none()); }
    }
}
