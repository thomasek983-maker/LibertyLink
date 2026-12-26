// SPDX-License-Identifier: GPL-3.0-only
// Start a bundled LLN3 relay and wait for its exact bind/discovery readiness.
// This module is independent of Tauri, so the real Go binary can be exercised
// without a game, GUI, or personal account.
use std::{
    io::{BufRead, BufReader},
    net::Ipv4Addr,
    path::Path,
    process::{Child, Command, Stdio},
    sync::mpsc,
    thread,
    time::{Duration, Instant},
};

pub(crate) fn stop(child: &mut Child) {
    // Closing the dedicated parent lifetime pipe is the normal relay stop.
    // If an unexpected process refuses to exit, reap it defensively.
    drop(child.stdin.take());
    let deadline=Instant::now()+Duration::from_millis(750);
    while Instant::now()<deadline {
        match child.try_wait() { Ok(Some(_))=>return, Ok(None)=>thread::sleep(Duration::from_millis(20)), Err(_)=>break }
    }
    if child.try_wait().ok().flatten().is_none() {
        let _ = child.kill();
    }
    let _ = child.wait();
}

pub(crate) fn valid_name(name:&str)->bool {
    let b=name.as_bytes();
    !b.is_empty() && b.len()<=32 && b[0].is_ascii_alphanumeric() && b[b.len()-1].is_ascii_alphanumeric() &&
        b.iter().all(|c|c.is_ascii_alphanumeric()||matches!(*c,b' '|b'_'|b'-'))
}

pub(crate) fn start(binary: &Path, bind: Ipv4Addr, port: u16, discovery: u16, name:&str) -> Result<Child, &'static str> {
    if !valid_name(name){return Err("Choose a 1–32 character private LAN display name.");}
    if port < 1024 || (discovery != 0 && (discovery < 1024 || discovery == port)) {
        return Err("Choose a game port distinct from the discovery port.");
    }
    let mut command=Command::new(binary);
    #[cfg(windows)] {
        use std::os::windows::process::CommandExt;
        command.creation_flags(0x08000000); // CREATE_NO_WINDOW
    }
    let mut child=command
        .args(["--bind",&bind.to_string(),"--port",&port.to_string(),"--discovery-port",&discovery.to_string(),"--parent-pipe","--name",name])
        .stdin(Stdio::piped()).stdout(Stdio::piped()).stderr(Stdio::null())
        .spawn().map_err(|_|"Could not start the bundled LAN relay.")?;
    let Some(stdout)=child.stdout.take() else {
        stop(&mut child);return Err("Could not verify the LAN relay startup.");
    };
    let game_line=format!("LLMP LLN3 native server listening {bind}:{port} (trusted LAN only; no authentication)");
    let discovery_line=format!("Discovery UDP {discovery}");
    let (tx,rx)=mpsc::sync_channel::<u8>(2);
    // Continue draining after readiness even when the receiver disappears.
    // Unknown output is ignored; only the audited relay messages count.
    thread::spawn(move || {
        let reader=BufReader::new(stdout);
        let (mut game_seen,mut discovery_seen)=(false,false);
        for line in reader.lines() {
            let Ok(line)=line else {break;};
            if !game_seen&&line==game_line {game_seen=true;let _=tx.try_send(1);}
            else if !discovery_seen&&discovery!=0&&line==discovery_line {discovery_seen=true;let _=tx.try_send(2);}
        }
    });
    let deadline=Instant::now()+Duration::from_secs(5);
    let mut game_ready=false;
    let mut discovery_ready=discovery==0;
    while Instant::now()<deadline {
        if let Ok(Some(_))=child.try_wait() {
            stop(&mut child);return Err("LAN relay exited before binding both ports. Check the network interface and port conflicts.");
        }
        let remaining=deadline.saturating_duration_since(Instant::now());
        match rx.recv_timeout(remaining.min(Duration::from_millis(100))) {
            Ok(1)=>game_ready=true,
            Ok(2)=>discovery_ready=true,
            Ok(_)=>{},
            Err(mpsc::RecvTimeoutError::Disconnected)=>break,
            Err(mpsc::RecvTimeoutError::Timeout)=>{},
        }
        if game_ready&&discovery_ready {
            match child.try_wait() {
                Ok(None)=>return Ok(child),
                _=>break,
            }
        }
    }
    stop(&mut child);
    Err("LAN relay did not confirm both ports. Check the selected interface and close any existing relay.")
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::{net::UdpSocket,path::PathBuf};
    fn binary()->PathBuf {PathBuf::from(std::env::var("LL_TEST_RELAY").expect("LL_TEST_RELAY must name the actual built Go relay"))}
    fn socket()->UdpSocket {UdpSocket::bind((Ipv4Addr::LOCALHOST,0)).unwrap()}
    fn port(s:&UdpSocket)->u16 {s.local_addr().unwrap().port()}
    #[test]
    fn actual_relay_success_requires_both_binds() {
        let a=socket();let b=socket();let p=port(&a);let d=port(&b);drop((a,b));
        let mut child=start(&binary(),Ipv4Addr::LOCALHOST,p,d,"Fixture LAN").unwrap();
        assert!(child.try_wait().unwrap().is_none());
        assert!(UdpSocket::bind((Ipv4Addr::LOCALHOST,p)).is_err());
        assert!(UdpSocket::bind((Ipv4Addr::LOCALHOST,d)).is_err());
        stop(&mut child);
        assert!(UdpSocket::bind((Ipv4Addr::LOCALHOST,p)).is_ok());
        assert!(UdpSocket::bind((Ipv4Addr::LOCALHOST,d)).is_ok());
    }
    #[test]
    fn parent_pipe_eof_releases_both_ports_without_kill() {
        let a=socket();let b=socket();let p=port(&a);let d=port(&b);drop((a,b));
        let mut child=start(&binary(),Ipv4Addr::LOCALHOST,p,d,"Fixture LAN").unwrap();
        let parent=child.stdin.take().expect("launcher must hold the lifetime pipe");
        assert!(child.try_wait().unwrap().is_none());
        drop(parent);
        let deadline=Instant::now()+Duration::from_secs(3);
        loop {
            if let Some(status)=child.try_wait().unwrap(){assert!(status.success());break;}
            if Instant::now()>=deadline{stop(&mut child);panic!("relay outlived its parent pipe");}
            thread::sleep(Duration::from_millis(25));
        }
        assert!(UdpSocket::bind((Ipv4Addr::LOCALHOST,p)).is_ok());
        assert!(UdpSocket::bind((Ipv4Addr::LOCALHOST,d)).is_ok());
    }
    #[test]
    fn occupied_game_and_discovery_ports_never_report_success() {
        let occupied=socket();let game=port(&occupied);
        let b=socket();let d=port(&b);drop(b);
        assert!(start(&binary(),Ipv4Addr::LOCALHOST,game,d,"Fixture LAN").is_err());
        let next=socket();let p=port(&next);drop(next);
        assert!(start(&binary(),Ipv4Addr::LOCALHOST,p,game,"Fixture LAN").is_err());
        // The helper reaps the failed relay rather than leaving its game port.
        assert!(UdpSocket::bind((Ipv4Addr::LOCALHOST,p)).is_ok());
        assert!(UdpSocket::bind((Ipv4Addr::LOCALHOST,game)).is_err());
    }
    #[test]
    fn invalid_names_refuse_without_spawn() {
        for name in ["", " leading", "trailing-", "bad/name", "bad\nname", "Příliš", "123456789012345678901234567890123"] {
            assert!(!valid_name(name));
            assert!(start(Path::new("not-a-program"),Ipv4Addr::LOCALHOST,27890,27891,name).is_err());
        }
        assert!(valid_name("Friends-LAN_2"));
    }
    #[test]
    fn conflicting_ports_refuse_without_spawn() {
        assert!(start(Path::new("not-a-program"),Ipv4Addr::LOCALHOST,27891,27891,"Fixture LAN").is_err());
    }
}
