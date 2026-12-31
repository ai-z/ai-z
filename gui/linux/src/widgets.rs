// SPDX-License-Identifier: MIT
use crate::{
    model::{Actions, Commands, Node},
    plot,
};
use adw::prelude::*;
use gtk::{
    Align, Box as Container, Button, Grid, Label, Orientation::*, PolicyType, ScrolledWindow,
    Widget,
};

pub fn send(tx: &Commands, action: &str) {
    let _ = tx.send(action.into());
}

pub fn find_widget(widget: &Widget, matches: fn(&Widget) -> bool) -> Option<Widget> {
    if matches(widget) {
        return Some(widget.clone());
    }
    let mut next = widget.first_child();
    while let Some(child) = next {
        if let Some(found) = find_widget(&child, matches) {
            return Some(found);
        }
        next = child.next_sibling();
    }
    None
}

pub fn text(s: &str, class: &str) -> Label {
    let l = Label::builder()
        .label(s)
        .valign(Align::Center)
        .xalign(0.)
        .build();
    classes(&l, class);
    l
}

pub fn classes(widget: &impl IsA<Widget>, list: &str) {
    let desired: Vec<_> = list.split_whitespace().collect();
    if !widget
        .css_classes()
        .iter()
        .map(|s| s.as_str())
        .eq(desired.iter().copied())
    {
        widget.set_css_classes(&desired);
    }
}

fn set_text(label: &Label, value: &str) {
    if label.text() != value {
        label.set_text(value);
    }
}

fn action_button(action: &str, tx: &Commands) -> Button {
    let button = Button::builder().valign(Align::Center).build();
    let command = action.to_owned();
    let tx = tx.clone();
    button.connect_clicked(move |_| send(&tx, &command));
    button
}

// Reuse each matching child on a refresh. Scrollers, focus, entries and
// controllers stay attached while labels and chart samples change.
pub struct Children<'a> {
    parent: &'a Container,
    tx: &'a Commands,
    prev: Option<Widget>,
    next: Option<Widget>,
}

impl Drop for Children<'_> {
    fn drop(&mut self) {
        while let Some(child) = self.next.take() {
            self.next = child.next_sibling();
            self.parent.remove(&child);
        }
    }
}

impl<'a> Children<'a> {
    pub fn new(parent: &'a Container, tx: &'a Commands) -> Self {
        Self {
            parent,
            tx,
            prev: None,
            next: parent.first_child(),
        }
    }

    pub fn get<T: IsA<Widget> + Clone>(&mut self, key: &str, make: impl FnOnce() -> T) -> T {
        if let Some(w) = &self.next {
            if w.widget_name() == key {
                if let Ok(current) = w.clone().downcast::<T>() {
                    self.prev = self.next.take();
                    self.next = current.next_sibling();
                    return current;
                }
            }
        }
        if let Some(old) = self.next.take() {
            self.next = old.next_sibling();
            self.parent.remove(&old);
        }
        let w = make();
        w.set_widget_name(key);
        self.parent.insert_child_after(&w, self.prev.as_ref());
        self.prev = Some(w.clone().upcast());
        w
    }

    fn container(&mut self, key: &str, orientation: gtk::Orientation, gap: i32) -> Container {
        let b = self.get(key, || Container::new(orientation, gap));
        b.set_orientation(orientation);
        b.set_spacing(gap);
        b
    }

    pub fn label(&mut self, value: &str, class: &str, expand: bool) -> Label {
        let w = self.get("text", || text("", class));
        classes(&w, class);
        w.set_hexpand(expand);
        w.set_xalign(0.);
        set_text(&w, value);
        w
    }

    pub fn button(&mut self, label: &str, action: &str, class: &str) -> Button {
        let tx = self.tx;
        let b = self.get(&format!("action-{action}"), || action_button(action, tx));
        if b.label().as_deref() != Some(label) {
            b.set_label(label);
        }
        classes(&b, class);
        b
    }

    pub fn tools(&mut self, actions: &Actions) {
        for [label, action] in actions {
            let class = match action.as_str() {
                "save" | "suite" => "suggested-action",
                _ => "",
            };
            self.button(label, action, class);
        }
    }

    fn fields(&mut self, node: &Node) {
        for [key, value] in &node.fields {
            let row = self.container("field", Horizontal, 12);
            let mut line = Children::new(&row, self.tx);
            let key = line.label(key, "dim", true);
            key.set_wrap(true);
            key.set_wrap_mode(gtk::pango::WrapMode::WordChar);
            let val = line.label(value, "minor", false);
            val.set_wrap(true);
            val.set_wrap_mode(gtk::pango::WrapMode::WordChar);
            val.set_xalign(1.);
            val.set_selectable(true);
        }
    }

    fn properties(&mut self, node: &Node) {
        if node.fields.is_empty() {
            return;
        }

        // Share the label width within each card. The value column takes
        // the remaining space so long device properties can wrap in place.
        let grid = self.get(&format!("properties-{}", node.fields.len()), || {
            Grid::builder().column_spacing(14).row_spacing(2).build()
        });
        for (row, pair) in node.fields.iter().enumerate() {
            for (col, value) in pair.iter().enumerate() {
                let label = if let Some(cell) = grid.child_at(col as i32, row as i32) {
                    cell.downcast::<Label>().unwrap()
                } else {
                    let label = text("", if col == 0 { "dim" } else { "minor" });
                    label.set_valign(Align::Start);
                    label.set_wrap(true);
                    label.set_wrap_mode(gtk::pango::WrapMode::WordChar);
                    if col == 0 {
                        label.set_max_width_chars(18);
                    } else {
                        label.set_hexpand(true);
                        label.set_selectable(true);
                    }
                    grid.attach(&label, col as i32, row as i32, 1, 1);
                    label
                };
                set_text(&label, value);
            }
        }
    }

    fn headline(&mut self, n: &Node) {
        if n.title.is_empty()
            && n.detail.is_empty()
            && n.value.is_empty()
            && n.extra.is_empty()
            && n.tools.is_empty()
        {
            return;
        }
        let row = self.container("headline", Horizontal, 9);
        let mut line = Children::new(&row, self.tx);
        if !n.action.is_empty() {
            let arrow = if matches!(n.action.as_str(), "3" | "6" | "F5") {
                "↗"
            } else if n.folded {
                "▸"
            } else {
                "▾"
            };
            line.button(
                &format!("{arrow}  {}", n.title),
                &n.action,
                "flat compact section",
            );
        } else if !n.title.is_empty() {
            let title = line.label(
                &n.title,
                if n.kind == "metric" { "" } else { "section" },
                false,
            );
            title.set_ellipsize(gtk::pango::EllipsizeMode::End);
            title.set_width_chars(1);
        }
        let detail = line.label(&n.detail, "dim", true);
        if n.kind == "hardware" {
            detail.set_wrap(true);
            detail.set_wrap_mode(gtk::pango::WrapMode::WordChar);
        } else {
            detail.set_ellipsize(gtk::pango::EllipsizeMode::End);
        }
        detail.set_tooltip_text((!n.detail.is_empty()).then_some(&n.detail));
        if !n.extra.is_empty() {
            line.label(
                &n.extra,
                if n.plot.as_ref().is_some_and(|p| p.bar) {
                    "dim"
                } else {
                    "hot minor"
                },
                false,
            );
        }
        if !n.value.is_empty() {
            line.label(&n.value, &format!("number {}", n.color), false);
        }
        line.tools(&n.tools);
    }

    fn setting(&mut self, n: &Node) {
        let row = self.container("setting", Horizontal, 10);
        classes(&row, if n.selected { "recent" } else { "" });
        let mut line = Children::new(&row, self.tx);
        let label = line.label(&n.title, "", true);
        label.set_wrap(true);
        if n.action.starts_with("edit ") {
            let tx = self.tx.clone();
            let button = line.get(&format!("{}-{}", n.action, n.value), || {
                let b = Button::new();
                let item = n.title.clone();
                let current = n.value.clone();
                let action = n.action.clone();
                b.connect_clicked(move |button| {
                    let dialog = adw::AlertDialog::builder().heading(&item).build();
                    let entry = gtk::Entry::builder()
                        .text(&current)
                        .max_length(2048)
                        .activates_default(true)
                        .build();
                    dialog.set_extra_child(Some(&entry));
                    dialog.add_response("cancel", "Cancel");
                    dialog.add_response("apply", "Apply");
                    dialog.set_default_response(Some("apply"));
                    dialog.set_close_response("cancel");
                    let tx = tx.clone();
                    let action = action.clone();
                    let edit = entry.clone();
                    dialog.connect_response(Some("apply"), move |_, _| {
                        send(&tx, &format!("{} {}", action, edit.text().trim()));
                    });
                    dialog.present(Some(button));
                    entry.grab_focus();
                });
                b
            });
            if button.child().is_none() {
                let label = text(
                    if n.value.is_empty() {
                        "Set…"
                    } else {
                        &n.value
                    },
                    "",
                );
                label.set_max_width_chars(36);
                label.set_ellipsize(gtk::pango::EllipsizeMode::End);
                button.set_child(Some(&label));
            }
            if n.editing {
                button.emit_clicked();
            }
        } else if !n.action.is_empty() {
            line.tools(&n.tools);
            line.button(&n.value, &n.action, "");
        } else {
            line.label("N/A", "dim", false);
        }
    }

    fn table(&mut self, n: &Node) {
        if n.rows.is_empty() {
            return;
        }
        let rows = n.rows.len();
        let columns = n.columns.len();
        let scroll = self.get(&format!("table-{columns}"), || {
            let grid = Grid::builder().hexpand(true).build();
            ScrolledWindow::builder()
                .vscrollbar_policy(PolicyType::Never)
                .hscrollbar_policy(PolicyType::Automatic)
                .child(&grid)
                .build()
        });
        let Some(grid) = scroll
            .child()
            .and_then(|w| w.downcast::<gtk::Viewport>().ok())
            .and_then(|vp| vp.child())
            .and_then(|w| w.downcast::<Grid>().ok())
        else {
            return;
        };
        while grid.child_at(0, rows as i32 + 1).is_some() {
            grid.remove_row(rows as i32 + 1);
        }
        for (r, row) in std::iter::once(&n.columns).chain(n.rows.iter()).enumerate() {
            let actions = if r == 0 {
                Some(&n.sort)
            } else {
                n.links.get(r - 1)
            };
            let highlight = r > 0 && (n.highlight == Some(r - 1) || r + n.recent > rows);
            for (i, s) in row.iter().enumerate() {
                let key = actions.and_then(|a| a.get(i)).map_or("", String::as_str);
                let cell = if let Some(existing) = grid.child_at(i as i32, r as i32) {
                    existing.downcast::<Container>().unwrap()
                } else {
                    let b = Container::new(Horizontal, 0);
                    b.set_hexpand(true);
                    grid.attach(&b, i as i32, r as i32, 1, 1);
                    b
                };
                classes(
                    &cell,
                    if highlight {
                        "recent"
                    } else if r == 0 || (r - 1) / n.recent.max(1) % 2 == 1 {
                        "band"
                    } else {
                        ""
                    },
                );
                let mut line = Children::new(&cell, self.tx);
                if key.is_empty() {
                    let tone = match n
                        .columns
                        .get(i)
                        .and_then(|c| c.lines().next())
                        .unwrap_or("")
                    {
                        "util" | "GPU %" | "GPU % ↓" => "gpu",
                        "rxpci" => "read",
                        "txpci" => "write",
                        "Time" => "dim",
                        _ => "",
                    };
                    let class = if r == 0 {
                        "heading".to_string()
                    } else {
                        format!("cell {tone}")
                    };
                    let l = line.label(s, &class, true);
                    let centered = n.columns.get(1).is_some_and(|unit| unit == "Unit") && i >= 2;
                    l.set_xalign(if i == 0 {
                        0.
                    } else if centered {
                        0.5
                    } else {
                        1.
                    });
                    if i == 0 || s.chars().count() > 28 {
                        l.set_ellipsize(gtk::pango::EllipsizeMode::End);
                        l.set_width_chars(if i == 0 && n.columns[0] == "Time" {
                            12
                        } else {
                            8
                        });
                        l.set_max_width_chars(28);
                        l.set_tooltip_text(Some(s));
                    } else if l.width_chars() != -1 {
                        l.set_width_chars(-1);
                        l.set_max_width_chars(-1);
                        l.set_ellipsize(gtk::pango::EllipsizeMode::None);
                        l.set_tooltip_text(None);
                    }
                } else {
                    let b = line.button(s, key, "flat compact");
                    b.set_hexpand(true);
                    b.set_tooltip_text(if key.starts_with("run ") {
                        Some("Run this benchmark")
                    } else {
                        Some(s)
                    });
                }
            }
        }
    }

    fn device(&mut self, n: &Node, narrow: bool) {
        let row = self.container("device", if narrow { Vertical } else { Horizontal }, 14);
        classes(
            &row,
            if n.selected {
                "card panel selected"
            } else {
                "card panel"
            },
        );
        let mut split = Children::new(&row, self.tx);
        let summary = split.container("summary", Vertical, 5);
        summary.set_width_request(if narrow { -1 } else { 227 });
        summary.set_hexpand(false);
        let mut info = Children::new(&summary, self.tx);
        let arrow = if n.folded { "▸" } else { "▾" };
        info.button(
            &format!("{arrow}   {}", n.title),
            &n.action,
            "flat section compact",
        )
        .set_halign(Align::Start);
        if !n.detail.is_empty() {
            let detail = info.label(&n.detail, "dim", false);
            detail.set_ellipsize(gtk::pango::EllipsizeMode::End);
            detail.set_max_width_chars(25);
            detail.set_tooltip_text(Some(&n.detail));
        }
        if n.folded {
            return;
        }
        info.fields(n);
        if !narrow {
            split.get("separator", || gtk::Separator::new(Vertical));
        }
        let plots = split.container("plots", Vertical, 5);
        plots.set_hexpand(true);
        let mut children = Children::new(&plots, self.tx);
        for metric in &n.children {
            children.node(metric, narrow);
        }
    }

    pub fn node(&mut self, n: &Node, narrow: bool) {
        if n.kind == "device" {
            return self.device(n, narrow);
        }
        if n.kind == "setting" {
            return self.setting(n);
        }
        let card = matches!(
            n.kind.as_str(),
            "card" | "table" | "hardware" | "properties"
        );
        let row = n.kind == "row";
        let group = self.container(
            &n.kind,
            if row { Horizontal } else { Vertical },
            if row {
                14
            } else if n.kind == "column" {
                10
            } else {
                6
            },
        );
        group.set_homogeneous(row);
        group.set_hexpand(true);
        classes(
            &group,
            if card && n.selected {
                "card panel selected"
            } else if card {
                "card panel"
            } else {
                ""
            },
        );
        let mut inner = Children::new(&group, self.tx);
        inner.headline(n);
        if let Some(p) = &n.plot {
            let key = if p.inspect { "inspect" } else { "plot" };
            let area = inner.get(key, || plot::create(self.tx, p.inspect));
            plot::update(&area, p, &n.color);
        }
        if n.kind == "table" {
            inner.table(n);
        }
        if matches!(n.kind.as_str(), "hardware" | "properties") {
            inner.properties(n);
        } else {
            inner.fields(n);
        }
        for child in &n.children {
            inner.node(child, narrow);
        }
    }
}
