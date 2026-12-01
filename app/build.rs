// Windows: icon and version information in the exe (shown by Explorer and the taskbar).
fn main() {
    println!("cargo:rerun-if-changed=assets/icon.ico");
    if std::env::var("CARGO_CFG_TARGET_OS").as_deref() == Ok("windows") {
        let mut r = winresource::WindowsResource::new();
        r.set_icon("assets/icon.ico");
        r.set("ProductName", "Darkest Hour Manager");
        r.set("FileDescription", "Darkest Hour Manager");
        r.set("LegalCopyright", "MIT license, github.com/MatyasZsombor/darkest-hour-net");
        if let Err(e) = r.compile() {
            panic!("Windows resources (icon): {e}");
        }
    }
}
