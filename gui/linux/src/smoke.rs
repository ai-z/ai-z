// SPDX-License-Identifier: MIT
use crate::{
    model::{Commands, Node, Page},
    widgets::send,
};
use adw::prelude::*;
use gtk::{gsk, Snapshot, WidgetPaintable};
use std::time::{Duration, Instant};

// Exercise the same worker and GTK widgets as a normal launch. Never run
// benchmarks, open an external endpoint, import a file or persist settings.
const STEPS: &[(&str, &str)] = &[
    ("1", "1"),
    ("2", "2"),
    ("inspect 980", "2"),
    ("gpu", "2"),
    ("space", "2"),
    ("3", "3"),
    ("4", "4"),
    ("menu", "4"),
    ("choose 0", "4"),
    ("6", "6"),
    ("7", "7"),
    ("F5", "F5"),
    ("F4", "F4"),
    ("back", "1"),
    ("F1", "F1"),
    ("F2", "F2"),
    ("right", "F2"),
    ("left", "F2"),
    ("F3", "F3"),
    ("1", "1"),
    ("configure", "settings"),
    ("back", "1"),
    ("6", "6"),
    ("configure", "settings"),
    ("edit 3 invalid-endpoint", "settings"),
    ("edit 3 http://localhost:8080", "settings"),
    ("back", "6"),
];

fn contains(node: &Node, matches: fn(&Node) -> bool) -> bool {
    matches(node) || node.children.iter().any(|child| contains(child, matches))
}

fn check_appearance(window: &adw::ApplicationWindow) -> bool {
    use adw::ColorScheme;
    let style = adw::StyleManager::default();
    for (key, scheme) in [
        ("dark", ColorScheme::ForceDark),
        ("light", ColorScheme::ForceLight),
        ("system", ColorScheme::Default),
    ] {
        let target = key.to_variant();
        if WidgetExt::activate_action(window, "win.appearance", Some(&target)).is_err()
            || window.action_state("appearance").as_ref() != Some(&target)
            || style.color_scheme() != scheme
            || window.has_css_class("dark") != style.is_dark()
        {
            eprintln!("UI smoke failed to switch appearance to {key}");
            return false;
        }
    }
    true
}

pub struct Test {
    start: Instant,
    step: usize,
    observed: Option<Instant>,
}

impl Test {
    pub fn new() -> Self {
        Self {
            start: Instant::now(),
            step: 0,
            observed: None,
        }
    }
    pub fn observe(&mut self, f: &Page) {
        if self.observed.is_some()
            || f.tick < 2
            || f.page != STEPS[self.step].1
            || f.root.kind.is_empty()
        {
            return;
        }
        let ready = match STEPS[self.step].0 {
            "1" => {
                contains(&f.root, |n| n.action == "6")
                    && contains(&f.root, |n| {
                        n.plot
                            .as_ref()
                            .is_some_and(|p| p.values.iter().any(Option::is_some))
                    })
            }
            "inspect 980" => {
                !f.status.is_empty()
                    && contains(&f.root, |n| {
                        n.plot
                            .as_ref()
                            .is_some_and(|p| p.inspect && p.cursor.is_some())
                    })
            }
            "gpu" => f.gpu == 1,
            "space" => f.status.is_empty(),
            "3" => contains(&f.root, |n| !n.rows.is_empty() && n.recent == 1),
            "menu" => f.picker,
            "choose 0" => {
                f.title == "H. Bars"
                    && contains(&f.root, |n| n.plot.as_ref().is_some_and(|p| p.bar))
            }
            "6" | "7" => {
                f.connection
                    .as_ref()
                    .is_some_and(|c| c.demo && c.profiles.is_empty())
                    && f.server == "demo"
                    && f.servers.len() == 1
                    && contains(&f.root, |n| n.title == "KV cache" && n.plot.is_some())
                    && if f.page == "6" {
                        contains(&f.root, |n| n.title == "Generation" && n.plot.is_some())
                            && contains(&f.root, |n| n.title == "Prefill" && n.plot.is_some())
                    } else {
                        contains(&f.root, |n| {
                            n.title == "Model buffers" && !n.rows.is_empty()
                        }) && contains(&f.root, |n| n.title == "Layer placement")
                    }
            }
            "F5" => contains(&f.root, |n| !n.links.is_empty()),
            "F2" => {
                // CPU and System are present even on a machine without a GPU.
                f.root.kind == "row"
                    && f.root.children.len() >= 2
                    && contains(&f.root, |n| n.kind == "hardware" && !n.fields.is_empty())
            }
            "right" | "left" => {
                let column = usize::from(STEPS[self.step].0 == "right");
                f.root
                    .children
                    .get(column)
                    .is_some_and(|c| c.children.first().is_some_and(|card| card.selected))
            }
            "edit 3 invalid-endpoint" => !f.message.is_empty(),
            "edit 3 http://localhost:8080" => {
                f.message.is_empty() && contains(&f.root, |n| n.value == "http://localhost:8080")
            }
            _ => true,
        };
        if ready {
            self.observed = Some(Instant::now());
        }
    }
    pub fn advance(&mut self, tx: &Commands, w: &adw::ApplicationWindow) -> Option<bool> {
        if self.start.elapsed() > Duration::from_secs(30) {
            eprintln!("UI smoke timed out at {:?}", STEPS[self.step]);
            return Some(false);
        }
        if self.observed?.elapsed() < Duration::from_millis(140) {
            return None;
        }
        if let Some(dir) = std::env::var_os("AI_Z_GUI_CAPTURE_DIR") {
            let path = std::path::PathBuf::from(dir)
                .join(format!("{:02}-{}.png", self.step, STEPS[self.step].1));
            let snapshot = Snapshot::new();
            WidgetPaintable::new(Some(w)).snapshot(&snapshot, w.width() as f64, w.height() as f64);
            let node = snapshot.to_node()?;
            let renderer = gsk::CairoRenderer::new();
            renderer.realize(w.surface().as_ref()).ok()?;
            let image = renderer.render_texture(&node, None);
            renderer.unrealize();
            if let Err(e) = image.save_to_png(path) {
                eprintln!("{e}");
                return Some(false);
            }
        }
        self.step += 1;
        if self.step == STEPS.len() {
            return Some(check_appearance(w));
        }
        self.observed = None;
        send(tx, STEPS[self.step].0);
        None
    }
}
