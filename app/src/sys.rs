//! Small OS helpers: processes, Tailscale, opening folders, launching.
use std::path::Path;
use std::process::{Command, Stdio};

#[cfg(windows)]
fn hidden(cmd: &mut Command) -> &mut Command {
    use std::os::windows::process::CommandExt;
    cmd.creation_flags(0x0800_0000) // CREATE_NO_WINDOW: no console flash
}
#[cfg(not(windows))]
fn hidden(cmd: &mut Command) -> &mut Command {
    cmd
}

fn output(cmd: &mut Command) -> Option<String> {
    let out = hidden(cmd).stdin(Stdio::null()).stderr(Stdio::null()).output().ok()?;
    out.status.success().then(|| String::from_utf8_lossy(&out.stdout).into_owned())
}

/// Why hosting on `port` would fail right now (another program uses it), or None if free.
/// The game needs both TCP and UDP on the port.
pub fn port_problem(port: u16) -> Option<String> {
    let any = std::net::Ipv4Addr::UNSPECIFIED;
    let tcp = std::net::TcpListener::bind((any, port)).err();
    let udp = std::net::UdpSocket::bind((any, port)).err();
    let used = |e: &std::io::Error| e.kind() == std::io::ErrorKind::AddrInUse;
    match (tcp, udp) {
        (None, None) => None,
        (Some(e), _) | (_, Some(e)) if used(&e) => {
            Some(format!("Port {port} is used by another program on this computer, so hosting will not work. Close that program or choose another port."))
        }
        (Some(e), _) | (_, Some(e)) => Some(format!("Port {port} cannot be used for hosting: {e}")),
    }
}

/// Is Darkest Hour running (on this machine)?
pub fn game_running() -> bool {
    #[cfg(windows)]
    {
        output(Command::new("tasklist").args(["/FI", "IMAGENAME eq Darkest Hour.exe", "/NH"]))
            .is_some_and(|s| s.contains("Darkest Hour.exe"))
    }
    #[cfg(not(windows))]
    {
        procs_named(|comm| comm == "Darkest Hour.ex" || comm == "Darkest Hour.exe").next().is_some()
    }
}

#[cfg(not(windows))]
fn procs_named(f: impl Fn(&str) -> bool) -> impl Iterator<Item = std::path::PathBuf> {
    std::fs::read_dir("/proc").into_iter().flatten().flatten().filter_map(move |e| {
        let comm = std::fs::read_to_string(e.path().join("comm")).ok()?;
        f(comm.trim()).then(|| e.path())
    })
}

/// Is a wineserver running for this prefix? It would overwrite our user.reg edit on exit.
/// wineserver's working directory is /tmp/.wine-UID/server-DEV-INODE of the prefix.
#[cfg(not(windows))]
pub fn wineserver_running(prefix: &Path) -> bool {
    use std::os::unix::fs::MetadataExt;
    let Ok(m) = std::fs::metadata(prefix) else { return false };
    let tag = format!("server-{:x}-{:x}", m.dev(), m.ino());
    procs_named(|c| c == "wineserver")
        .any(|p| std::fs::read_link(p.join("cwd")).is_ok_and(|cwd| cwd.ends_with(&tag)))
}
#[cfg(windows)]
pub fn wineserver_running(_prefix: &Path) -> bool {
    false
}

/// This machine's Tailscale IPv4, if Tailscale is installed and up.
pub fn tailscale_ip() -> Option<String> {
    let mut cands = vec!["tailscale".to_string()];
    if cfg!(windows) {
        cands.push(r"C:\Program Files\Tailscale\tailscale.exe".into());
    }
    cands.iter().find_map(|exe| {
        let s = output(Command::new(exe).args(["ip", "-4"]))?;
        let ip = s.lines().next()?.trim().to_string();
        (!ip.is_empty()).then_some(ip)
    })
}

/// Open a folder or file in the system file manager / default app.
pub fn open(path: &Path) -> std::io::Result<()> {
    let mut cmd = if cfg!(windows) { Command::new("explorer") } else { Command::new("xdg-open") };
    hidden(&mut cmd).arg(path).stdout(Stdio::null()).stderr(Stdio::null()).spawn().map(drop)
}

/// Start a program detached from the app (it keeps running when the app closes).
/// Start a launcher (Lutris, Wine). If it exits within 20 s and the game is not running,
/// the receiver gets the reason (the launcher's last error lines).
pub fn spawn_watched(cmd: &mut Command) -> std::io::Result<std::sync::mpsc::Receiver<String>> {
    use std::io::Read;
    let mut child = hidden(cmd).stdin(Stdio::null()).stdout(Stdio::null()).stderr(Stdio::piped()).spawn()?;
    let (tx, rx) = std::sync::mpsc::channel();
    let mut err = child.stderr.take();
    std::thread::spawn(move || {
        let t = std::time::Instant::now();
        let mut text = String::new();
        if let Some(e) = err.as_mut() {
            let _ = e.read_to_string(&mut text); // ends when the launcher exits
        }
        let status = child.wait();
        if t.elapsed().as_secs() < 20 && !game_running() {
            // Lutris lines start with "2026-12-01 12:14:38,376: "; keep the message only.
            let lines: Vec<&str> = text
                .lines()
                .map(|l| match l.split_once(": ") {
                    Some((ts, rest)) if ts.len() >= 19 && ts.starts_with(|c: char| c.is_ascii_digit()) => rest,
                    _ => l,
                })
                .filter(|l| !l.trim().is_empty())
                .collect();
            let tail = lines[lines.len().saturating_sub(3)..].join("\n");
            let code = status.map(|s| s.to_string()).unwrap_or_default();
            let _ = tx.send(if tail.is_empty() { format!("The game did not start ({code}).") } else { format!("The game did not start:\n{tail}") });
        }
    });
    Ok(rx)
}

#[allow(dead_code)]
pub fn spawn(cmd: &mut Command) -> std::io::Result<()> {
    hidden(cmd).stdin(Stdio::null()).stdout(Stdio::null()).stderr(Stdio::null()).spawn().map(drop)
}
