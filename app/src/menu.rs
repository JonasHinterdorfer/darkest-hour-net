//! Linux: an entry in the desktop's app menu (~/.local/share/applications) with the icon.
//! Points at wherever this program file is; kept up to date when the file moves.
use std::fs;
use std::path::PathBuf;

const ICON: &[u8] = include_bytes!("../assets/icon-256.png");

fn desktop_file() -> Option<PathBuf> {
    Some(dirs::data_dir()?.join("applications/dhmanager.desktop"))
}

fn icon_file() -> Option<PathBuf> {
    Some(dirs::data_dir()?.join("icons/hicolor/256x256/apps/dhmanager.png"))
}

/// Quote a path for the desktop entry's Exec line (freedesktop rules).
fn exec_quote(p: &str) -> String {
    let mut s = String::from("\"");
    for c in p.chars() {
        if matches!(c, '"' | '`' | '$' | '\\') {
            s.push('\\');
        }
        s.push(c);
    }
    s.push('"');
    // In a desktop file, a literal backslash is written as two.
    s.replace('\\', "\\\\")
}

fn entry_text() -> Option<String> {
    let exe = std::env::current_exe().ok()?;
    Some(format!(
        "[Desktop Entry]\nType=Application\nName=Darkest Hour Manager\n\
         Comment=Multiplayer fix and display settings for Darkest Hour\n\
         Exec={}\nIcon=dhmanager\nTerminal=false\nCategories=Game;\nStartupWMClass=dhmanager\n",
        exec_quote(&exe.to_string_lossy())
    ))
}

pub fn installed() -> bool {
    desktop_file().is_some_and(|f| f.is_file())
}

pub fn add() -> Result<String, String> {
    let (Some(desk), Some(icon), Some(text)) = (desktop_file(), icon_file(), entry_text()) else {
        return Err("Could not find the app menu folder.".into());
    };
    for (path, data) in [(&icon, ICON), (&desk, text.as_bytes())] {
        if let Some(d) = path.parent() {
            fs::create_dir_all(d).map_err(|e| format!("{}: {e}", d.display()))?;
        }
        fs::write(path, data).map_err(|e| format!("{}: {e}", path.display()))?;
    }
    Ok("Added to the app menu as \"Darkest Hour Manager\".".into())
}

pub fn remove() -> Result<String, String> {
    for p in [desktop_file(), icon_file()].into_iter().flatten() {
        match fs::remove_file(&p) {
            Err(e) if e.kind() != std::io::ErrorKind::NotFound => return Err(format!("{}: {e}", p.display())),
            _ => {}
        }
    }
    Ok("Removed from the app menu.".into())
}

/// If the entry exists but points elsewhere (the file was moved), point it here.
pub fn refresh() {
    if let (Some(desk), Some(text)) = (desktop_file(), entry_text()) {
        if fs::read_to_string(&desk).is_ok_and(|have| have != text) {
            let _ = fs::write(&desk, text);
        }
    }
}
