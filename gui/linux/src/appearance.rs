// SPDX-License-Identifier: MIT
use adw::{prelude::*, ApplicationWindow, ColorScheme, StyleManager};
use gtk::{gio, glib};

const CHOICES: [(&str, &str, ColorScheme); 3] = [
    ("system", "System", ColorScheme::Default),
    ("light", "Light", ColorScheme::ForceLight),
    ("dark", "Dark", ColorScheme::ForceDark),
];

fn update_colors(style: &StyleManager, window: &ApplicationWindow) {
    if style.is_dark() {
        window.add_css_class("dark");
    } else {
        window.remove_css_class("dark");
    }
    window.queue_draw();
}

pub fn install(window: &ApplicationWindow, smoke: bool) -> gio::Menu {
    // Keep the desktop preference separate from the terminal palette and
    // any unsaved edits to the shared configuration.
    let dir = glib::user_config_dir().join("ai-z");
    let path = dir.join("gui-appearance");
    let saved = std::fs::read_to_string(&path).unwrap_or_default();
    let (current, _, scheme) = CHOICES
        .into_iter()
        .find(|(key, _, _)| *key == saved.trim())
        .unwrap_or(CHOICES[0]);

    let style = StyleManager::default();
    style.set_color_scheme(scheme);
    update_colors(&style, window);
    let weak = window.downgrade();
    style.connect_dark_notify(move |style| {
        if let Some(window) = weak.upgrade() {
            update_colors(style, &window);
        }
    });

    let action = gio::SimpleAction::new_stateful(
        "appearance",
        Some(glib::VariantTy::STRING),
        &current.to_variant(),
    );
    let weak = window.downgrade();
    action.connect_change_state(move |action, value| {
        let Some(value) = value else { return };
        let Some((key, _, scheme)) = CHOICES
            .into_iter()
            .find(|(key, _, _)| Some(*key) == value.str())
        else {
            return;
        };
        action.set_state(value);
        style.set_color_scheme(scheme);
        if !smoke
            && (glib::mkdir_with_parents(&dir, 0o700) != 0
                || glib::file_set_contents(&path, key.as_bytes()).is_err())
        {
            if let Some(window) = weak.upgrade() {
                let dialog = adw::AlertDialog::builder()
                    .heading("Could not save appearance")
                    .body("This change will apply only to the current session.")
                    .build();
                dialog.add_response("close", "Close");
                dialog.present(Some(&window));
            }
        }
    });
    window.add_action(&action);

    let choices = gio::Menu::new();
    for (key, label, _) in CHOICES {
        choices.append(Some(label), Some(&format!("win.appearance::{key}")));
    }
    choices
}
