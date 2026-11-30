//! Files the app installs into the game folder, embedded so the app is a single file.
//! Built by tools/build-app.sh (shim + cnc-ddraw first).
macro_rules! file {
    ($p:literal) => {
        include_bytes!(concat!(env!("CARGO_MANIFEST_DIR"), "/../", $p))
    };
}
pub const DHNET_DLL: &[u8] = file!("build/dhnet.dll");
pub const MANIFEST: &[u8] = file!("shim/Darkest Hour.exe.manifest");
pub const DHNET_INI: &[u8] = file!("shim/dhnet.ini");
pub const DDRAW_DLL: &[u8] = file!("build/ddraw.dll");
pub const DDRAW_INI: &[u8] = file!("display/ddraw.ini");
