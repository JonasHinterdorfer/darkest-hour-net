#![cfg_attr(windows, windows_subsystem = "windows")]
//! Darkest Hour Manager: one window to install the multiplayer fix, set the display
//! scaling and start the game. No settings of its own beyond remembered folders.
mod game;
mod payload;
mod sys;

use eframe::egui::{self, Color32, RichText};
use game::{Install, State};

fn main() {
    if let Err(e) = run() {
        // A GUI app has no console: show the reason instead of silently exiting.
        rfd::MessageDialog::new()
            .set_title("Darkest Hour Manager")
            .set_description(format!("The window could not be opened:\n{e}"))
            .set_level(rfd::MessageLevel::Error)
            .show();
    }
}

fn run() -> eframe::Result {
    let opts = eframe::NativeOptions {
        viewport: egui::ViewportBuilder::default()
            .with_title("Darkest Hour Manager")
            .with_app_id("dhmanager")
            .with_inner_size([600.0, 560.0])
            .with_min_inner_size([480.0, 420.0]),
        ..Default::default()
    };
    eframe::run_native(
        "Darkest Hour Manager",
        opts,
        Box::new(|cc| {
            style(&cc.egui_ctx);
            Ok(Box::new(App::new()))
        }),
    )
}

/// Slightly larger text than egui's defaults; readable hint lines.
fn style(ctx: &egui::Context) {
    use egui::{FontFamily::Proportional, FontId, TextStyle};
    ctx.all_styles_mut(|st| {
        st.text_styles = [
            (TextStyle::Heading, FontId::new(21.0, Proportional)),
            (TextStyle::Body, FontId::new(15.0, Proportional)),
            (TextStyle::Button, FontId::new(15.0, Proportional)),
            (TextStyle::Small, FontId::new(13.0, Proportional)),
            (TextStyle::Monospace, FontId::new(14.0, egui::FontFamily::Monospace)),
        ]
        .into();
        st.spacing.item_spacing = egui::vec2(8.0, 7.0);
        st.spacing.button_padding = egui::vec2(8.0, 4.0);
    });
}

struct App {
    installs: Vec<Install>,
    sel: usize,
    state: Option<State>,
    running: bool,
    tailscale: Option<String>,
    msg: Option<(bool, String)>, // (is_error, text)
    last_poll: f64,
}

impl App {
    fn new() -> Self {
        let mut a = App {
            installs: game::detect(),
            sel: 0,
            state: None,
            running: false,
            tailscale: sys::tailscale_ip(),
            msg: None,
            last_poll: 0.0,
        };
        a.refresh();
        a
    }

    fn current(&self) -> Option<&Install> {
        self.installs.get(self.sel)
    }

    fn refresh(&mut self) {
        self.state = self.current().map(game::read_state);
        self.running = sys::game_running();
    }

    fn apply(&mut self, f: impl FnOnce(&Install) -> game::R) {
        let Some(i) = self.current().cloned() else { return };
        self.msg = Some(match f(&i) {
            Ok(m) => (false, m),
            Err(e) => (true, e),
        });
        self.refresh();
    }

    fn browse(&mut self) {
        let Some(dir) = rfd::FileDialog::new().set_title("Folder with Darkest Hour.exe").pick_folder() else {
            return;
        };
        match game::add_folder(dir) {
            Ok(i) => {
                self.installs = game::detect();
                self.sel = self.installs.iter().position(|o| o.dir == i.dir).unwrap_or(0);
                self.msg = None;
            }
            Err(e) => self.msg = Some((true, e)),
        }
        self.refresh();
    }

    fn game_section(&mut self, ui: &mut egui::Ui) {
        ui.horizontal(|ui| {
            ui.label("Game");
            let names: Vec<String> = self.installs.iter().map(|i| i.label.clone()).collect();
            let mut sel = self.sel;
            egui::ComboBox::from_id_salt("game")
                .width(ui.available_width() - 90.0)
                .selected_text(names.get(sel).cloned().unwrap_or_else(|| "Not found".into()))
                .show_ui(ui, |ui| {
                    for (n, name) in names.iter().enumerate() {
                        ui.selectable_value(&mut sel, n, name);
                    }
                });
            if sel != self.sel {
                self.sel = sel;
                self.msg = None;
                self.refresh();
            }
            if ui.button("Browse...").clicked() {
                self.browse();
            }
        });
        if let (Some(i), Some(s)) = (self.current(), &self.state) {
            ui.label(RichText::new(i.dir.display().to_string()).small().weak());
            if s.supported {
                ui.label("Version: GOG 1.05.2 (supported)");
            } else {
                ui.colored_label(
                    Color32::from_rgb(200, 120, 40),
                    format!(
                        "This Darkest Hour.exe is not the supported GOG 1.05.2 version (sha256 {}...). Changes are disabled.",
                        &s.hash[..s.hash.len().min(12)]
                    ),
                );
            }
        } else {
            ui.label("Darkest Hour was not found. Use Browse to pick the folder that contains Darkest Hour.exe.");
        }
        if self.running {
            ui.colored_label(Color32::from_rgb(200, 120, 40), "The game is running. Close it to change settings.");
        }
        if self.state.as_ref().is_some_and(|s| s.supported && (s.netfix_outdated || s.scaling_outdated)) {
            ui.colored_label(
                Color32::from_rgb(200, 120, 40),
                "The installed files are a different version than this app's. All players should use the same version.",
            );
            if ui.add_enabled(!self.running, egui::Button::new("Update now")).clicked() {
                self.apply(game::update);
            }
        }
    }

    fn multiplayer_section(&mut self, ui: &mut egui::Ui, s: &State, editable: bool) {
        ui.heading("Multiplayer");
        ui.label(RichText::new(format!("Version {}", env!("CARGO_PKG_VERSION"))).small().weak());
        let mut on = s.netfix;
        if ui.add_enabled(editable, egui::Checkbox::new(&mut on, "Multiplayer fix")).changed() {
            self.apply(|i| game::set_netfix(i, on));
        }
        ui.label(
            RichText::new(
                "Everyone in the game needs it. Host: Multiplayer > Internet > Host. \
                 Join: Multiplayer > Internet, type the host's IP, Join.",
            )
            .small()
            .weak(),
        );
        ui.horizontal(|ui| match &self.tailscale {
            Some(ip) => {
                ui.label(format!("Your Tailscale IP: {ip}"));
                if ui.small_button("Copy").clicked() {
                    ui.ctx().copy_text(ip.clone());
                    self.msg = Some((false, format!("Copied {ip}. Send it to the players who join you.")));
                }
            }
            None => {
                ui.label("Tailscale is not running (only needed to play over the internet).");
                if ui.small_button("Check again").clicked() {
                    self.tailscale = sys::tailscale_ip();
                }
            }
        });
        ui.label(RichText::new(format!("When you host, other players connect to port {}.", s.port)).small().weak());
    }

    fn display_section(&mut self, ui: &mut egui::Ui, s: &State, editable: bool) {
        ui.heading("Display");
        let res = s.res.map_or("unknown".to_string(), |(w, h)| format!("{w} x {h}"));
        let orig = s.orig.map_or("unknown resolution".to_string(), |((w, h), full)| {
            format!("{w} x {h}, {}", if full { "fullscreen" } else { "window" })
        });
        let current = if s.scaling { (s.res, true) } else { (None, false) };
        ui.add_enabled_ui(editable, |ui| {
            let mut choice = current;
            ui.radio_value(&mut choice, (None, false), format!("Original: {orig}, no scaling"));
            for (w, h, label) in game::SIZES {
                ui.radio_value(&mut choice, (Some((w, h)), true), label);
            }
            if s.scaling && !game::SIZES.iter().any(|(w, h, _)| s.res == Some((*w, *h))) {
                ui.label(format!("Currently scaled from {res}."));
            }
            if choice != current {
                self.apply(|i| game::set_display(i, choice.0));
            }
            if s.scaling {
                ui.horizontal(|ui| {
                    let mut window = s.window;
                    ui.radio_value(&mut window, false, "Fullscreen");
                    ui.radio_value(&mut window, true, "Window");
                    if window != s.window {
                        self.apply(|i| game::set_window(i, window));
                    }
                });
                ui.label(RichText::new("Alt+Enter switches while playing.").small().weak());
            }
        });
    }
}

impl eframe::App for App {
    fn update(&mut self, ctx: &egui::Context, _frame: &mut eframe::Frame) {
        // Notice the game starting/stopping (cheap; every 2 s).
        let now = ctx.input(|i| i.time);
        if now - self.last_poll > 2.0 {
            self.last_poll = now;
            let running = sys::game_running();
            if running != self.running {
                self.refresh();
            }
        }
        ctx.request_repaint_after(std::time::Duration::from_secs(2));

        egui::TopBottomPanel::bottom("actions").show(ctx, |ui| {
            ui.add_space(6.0);
            if let Some((err, text)) = &self.msg {
                let color = if *err { Color32::from_rgb(220, 80, 60) } else { ui.visuals().text_color() };
                ui.colored_label(color, text);
                ui.add_space(4.0);
            }
            ui.horizontal(|ui| {
                let have = self.current().is_some();
                let play = egui::Button::new(RichText::new("  Play  ").heading());
                if ui.add_enabled(have && !self.running, play).clicked() {
                    self.apply(game::play);
                }
                if ui.add_enabled(have, egui::Button::new("Open game folder")).clicked() {
                    if let Some(i) = self.current() {
                        let _ = sys::open(&i.dir);
                    }
                }
                let log = self.current().map(|i| i.dir.join("dhnet.log"));
                if ui.add_enabled(log.as_ref().is_some_and(|l| l.is_file()), egui::Button::new("Open log")).clicked() {
                    let _ = sys::open(log.as_ref().unwrap());
                }
                ui.with_layout(egui::Layout::right_to_left(egui::Align::Center), |ui| {
                    let can = have && !self.running && self.state.as_ref().is_some_and(|s| s.netfix || s.scaling);
                    if ui.add_enabled(can, egui::Button::new("Remove all")).clicked() {
                        self.apply(game::uninstall);
                    }
                });
            });
            ui.add_space(6.0);
        });

        egui::CentralPanel::default().show(ctx, |ui| {
            egui::ScrollArea::vertical().show(ui, |ui| {
                self.game_section(ui);
                if let Some(s) = self.state.clone() {
                    let editable = s.supported && !self.running;
                    ui.separator();
                    self.multiplayer_section(ui, &s, editable);
                    ui.separator();
                    self.display_section(ui, &s, editable);
                }
            });
        });
    }
}
