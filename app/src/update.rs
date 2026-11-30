//! Self-update from GitHub releases: check the latest release, download the app
//! file for this system, replace the running program and restart it.
//! The new app carries the new DLLs; after the restart it updates the game files.
use std::fs;
use std::path::{Path, PathBuf};
use std::time::Duration;

pub const REPO: &str = "MatyasZsombor/darkest-hour-net";
#[cfg(windows)]
const ASSET: &str = "dhmanager.exe";
#[cfg(not(windows))]
const ASSET: &str = "dhmanager";

#[derive(Clone, Debug)]
pub struct Release {
    pub version: String,
    pub url: String,
    pub page: String,
}

#[derive(serde::Deserialize)]
struct GhRelease {
    tag_name: String,
    html_url: String,
    assets: Vec<GhAsset>,
}

#[derive(serde::Deserialize)]
struct GhAsset {
    name: String,
    browser_download_url: String,
}

fn parse(v: &str) -> Vec<u64> {
    v.trim_start_matches('v').split(['.', '-', '+']).map_while(|p| p.parse().ok()).collect()
}

/// Is version `a` newer than `b`? ("0.10.0" > "0.9.1")
pub fn newer(a: &str, b: &str) -> bool {
    parse(a) > parse(b)
}

fn agent() -> ureq::Agent {
    ureq::Agent::config_builder()
        .timeout_global(Some(Duration::from_secs(60)))
        .user_agent(concat!("dhmanager/", env!("CARGO_PKG_VERSION")))
        .build()
        .into()
}

/// The latest release if it is newer than this app, None if up to date.
pub fn check() -> Result<Option<Release>, String> {
    let url = format!("https://api.github.com/repos/{REPO}/releases/latest");
    let r: GhRelease = agent()
        .get(&url)
        .header("Accept", "application/vnd.github+json")
        .call()
        .map_err(|e| format!("Could not check for updates: {e}"))?
        .body_mut()
        .read_json()
        .map_err(|e| format!("Could not read the update information: {e}"))?;
    if !newer(&r.tag_name, env!("CARGO_PKG_VERSION")) {
        return Ok(None);
    }
    let a = r
        .assets
        .iter()
        .find(|a| a.name == ASSET)
        .ok_or_else(|| format!("Version {} has no app file for this system.", r.tag_name))?;
    Ok(Some(Release {
        version: r.tag_name.trim_start_matches('v').to_string(),
        url: a.browser_download_url.clone(),
        page: r.html_url,
    }))
}

/// Download the new app and put it in place of the running one; returns the app's path.
pub fn install(rel: &Release) -> Result<PathBuf, String> {
    // Take the path now: on Linux, once replaced, the running program's path reads
    // ".../dhmanager (deleted)".
    let exe = std::env::current_exe().map_err(|e| e.to_string())?;
    let bytes = agent()
        .get(&rel.url)
        .call()
        .map_err(|e| format!("Download failed: {e}"))?
        .body_mut()
        .with_config()
        .limit(200 * 1024 * 1024)
        .read_to_vec()
        .map_err(|e| format!("Download failed: {e}"))?;
    // Sanity check: a program for this system (Windows PE / Linux ELF), not an error page.
    let magic: &[u8] = if cfg!(windows) { b"MZ" } else { b"\x7fELF" };
    if bytes.len() < 1_000_000 || !bytes.starts_with(magic) {
        return Err("The downloaded file is not a valid app for this system.".into());
    }
    let tmp = exe.with_extension("download");
    fs::write(&tmp, &bytes).map_err(|e| format!("Could not save the update next to the app: {e}"))?;
    #[cfg(unix)]
    {
        use std::os::unix::fs::PermissionsExt;
        let _ = fs::set_permissions(&tmp, fs::Permissions::from_mode(0o755));
    }
    let r = self_replace::self_replace(&tmp).map_err(|e| format!("Could not replace the app: {e}"));
    let _ = fs::remove_file(&tmp);
    r.map(|()| exe)
}

/// Start the new app and quit this one. `--updated` tells it to update the game files.
/// Returns only if the new app could not be started.
pub fn restart(exe: &Path) -> String {
    match std::process::Command::new(exe).arg("--updated").spawn() {
        Ok(_) => std::process::exit(0),
        Err(e) => e.to_string(),
    }
}
