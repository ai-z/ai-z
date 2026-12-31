// SPDX-License-Identifier: MIT
use crate::{
    model::{Commands, Connection, Page},
    widgets::{classes, send, text, Children},
};
use adw::prelude::*;
use gtk::{Align, Box as Container, Button, Label, Orientation::*};
use std::{cell::RefCell, rc::Rc};

struct Form {
    dialog: adw::Dialog,
    actions: Container,
    inputs: [gtk::Entry; 2],
    status: Label,
    spinner: gtk::Spinner,
}

impl Form {
    fn feedback(&self, message: &str, class: &str, busy: bool) {
        // The entry can still have keyboard focus when Enter submits it.
        for input in &self.inputs {
            input.set_editable(!busy);
        }
        self.actions.set_sensitive(!busy);
        self.dialog.set_can_close(!busy);
        self.spinner.set_spinning(busy);
        self.spinner.set_visible(busy);
        self.status.set_text(message);
        classes(&self.status, class);
    }
}

#[derive(Clone)]
pub struct Servers {
    tx: Commands,
    form: Rc<RefCell<Option<Form>>>,
}

impl Servers {
    pub fn new(tx: &Commands) -> Self {
        Self {
            tx: tx.clone(),
            form: Rc::default(),
        }
    }

    pub fn cancel_pending(&self, dialog: &adw::Dialog) -> bool {
        let busy = self
            .form
            .borrow()
            .as_ref()
            .is_some_and(|form| form.dialog == *dialog && form.spinner.is_spinning());
        if busy {
            send(&self.tx, "server cancel");
            dialog.force_close();
        }
        busy
    }

    fn open(&self, parent: &impl IsA<gtk::Widget>, url: &str, saved: Option<&str>, start: bool) {
        let dialog = adw::Dialog::builder()
            .title("Connect to LLM server")
            .content_width(460)
            .content_height(380)
            .build();
        let layout = adw::ToolbarView::new();
        layout.add_top_bar(&adw::HeaderBar::new());
        let body = Container::new(Vertical, 12);
        body.add_css_class("server-form");
        let fields = Container::new(Vertical, 9);
        let hint = text("Use a trusted HTTP or HTTPS base URL. AI-Z reads telemetry without sending prompts or credentials.", "dim");
        hint.set_wrap(true);
        fields.append(&hint);
        let address = gtk::Entry::builder()
            .placeholder_text("http://127.0.0.1:8080")
            .text(url)
            .max_length(2048)
            .activates_default(true)
            .build();
        let name = gtk::Entry::builder()
            .placeholder_text("Optional")
            .text(saved.unwrap_or_default())
            .max_length(64)
            .activates_default(true)
            .build();
        for (label, entry) in [("Server URL", &address), ("Name", &name)] {
            let title = text(label, "heading");
            title.set_mnemonic_widget(Some(entry));
            fields.append(&title);
            fields.append(entry);
        }
        let actions = Container::new(Horizontal, 8);
        if saved.is_some() {
            let forget = Button::with_label("Forget");
            forget.set_css_classes(&["flat", "error"]);
            let cmd = format!("server forget {url}");
            let tx = self.tx.clone();
            forget.connect_clicked(move |button| {
                let confirm = adw::AlertDialog::builder()
                    .heading("Forget this server?")
                    .body("This removes the saved address and disconnects it if active. Local discovery stays unchanged.")
                    .build();
                confirm.add_response("cancel", "Cancel");
                confirm.add_response("forget", "Forget");
                confirm.set_response_appearance("forget", adw::ResponseAppearance::Destructive);
                confirm.set_close_response("cancel");
                let (tx, cmd) = (tx.clone(), cmd.clone());
                confirm.connect_response(Some("forget"), move |_, _| send(&tx, &cmd));
                confirm.present(Some(button));
            });
            actions.append(&forget);
        }
        let spacer = Container::new(Horizontal, 0);
        spacer.set_hexpand(true);
        actions.append(&spacer);
        let connect = Button::with_label("Save and Connect");
        connect.add_css_class("suggested-action");
        for (button, command) in [
            (Button::with_label("Test"), "test"),
            (connect.clone(), "connect"),
        ] {
            let tx = self.tx.clone();
            let (address, name) = (address.clone(), name.clone());
            let previous = url.to_owned();
            let form = Rc::downgrade(&self.form);
            button.connect_clicked(move |_| {
                let Some(form) = form.upgrade() else { return };
                let current = form.borrow();
                let Some(form) = current.as_ref() else { return };
                form.feedback("Checking telemetry…", "dim", true);
                let profile = serde_json::json!({
                    "name": name.text().trim(), "url": address.text().trim(), "previous": previous
                });
                send(&tx, &format!("server {command} {profile}"));
            });
            actions.append(&button);
        }
        fields.append(&actions);
        body.append(&fields);
        let feedback = Container::new(Horizontal, 8);
        let spinner = gtk::Spinner::new();
        spinner.set_visible(false);
        feedback.append(&spinner);
        let status = text("", "dim");
        status.set_hexpand(true);
        status.set_wrap(true);
        status.set_wrap_mode(gtk::pango::WrapMode::WordChar);
        feedback.append(&status);
        let cancel = Button::with_label("Cancel");
        spinner
            .bind_property("spinning", &cancel, "visible")
            .sync_create()
            .build();
        feedback.append(&cancel);
        body.append(&feedback);
        let reset = status.clone();
        address.connect_changed(move |_| reset.set_text(""));
        let scroll = gtk::ScrolledWindow::builder()
            .hscrollbar_policy(gtk::PolicyType::Never)
            .child(&body)
            .build();
        layout.set_content(Some(&scroll));
        dialog.set_child(Some(&layout));
        dialog.set_default_widget(Some(&connect));
        dialog.set_focus(Some(&address));
        // Cancel immediately, before the closing animation completes.
        let tx = self.tx.clone();
        let weak = dialog.downgrade();
        cancel.connect_clicked(move |_| {
            send(&tx, "server cancel");
            if let Some(dialog) = weak.upgrade() {
                dialog.force_close();
            }
        });
        dialog.connect_close_attempt(move |_| cancel.emit_clicked());
        let weak = Rc::downgrade(&self.form);
        dialog.connect_closed(move |dialog| {
            if let Some(form) = weak.upgrade() {
                if form.borrow().as_ref().is_some_and(|f| f.dialog == *dialog) {
                    form.take();
                }
            }
        });
        self.form.replace(Some(Form {
            dialog: dialog.clone(),
            status,
            spinner,
            actions,
            inputs: [address, name],
        }));
        dialog.present(Some(parent));
        if start {
            connect.emit_clicked();
        }
    }

    fn picker(&self, page: &Page, data: &Connection) -> gtk::MenuButton {
        let pop = gtk::Popover::new();
        let list = Container::new(Vertical, 3);
        let menu = gtk::MenuButton::builder()
            .popover(&pop)
            .always_show_arrow(true)
            .valign(Align::Center)
            .build();
        let add_row = |label: &str, tip: &str, selected: bool| {
            let line = Container::new(Horizontal, 6);
            let title = text(label, "");
            title.set_ellipsize(gtk::pango::EllipsizeMode::Middle);
            title.set_max_width_chars(35);
            title.set_hexpand(true);
            let b = Button::builder()
                .child(&title)
                .hexpand(true)
                .tooltip_text(tip)
                .css_classes(["flat"])
                .build();
            if selected {
                b.add_css_class("current");
            }
            line.append(&b);
            list.append(&line);
            let weak = pop.downgrade();
            b.connect_clicked(move |_| {
                if let Some(p) = weak.upgrade() {
                    p.popdown();
                }
            });
            (line, b)
        };
        let mut caption = "Servers";
        let select = |button: &Button, id: &str| {
            let command = format!("server select {id}");
            let tx = self.tx.clone();
            button.connect_clicked(move |_| send(&tx, &command));
        };
        if !page.servers.is_empty() {
            list.append(&text("Local sources", "heading dim"));
        }
        for [label, id] in &page.servers {
            let current = *id == page.server;
            if current {
                caption = label;
            }
            let (_, b) = add_row(label, label, current);
            select(&b, id);
        }
        let mut urls: Vec<_> = data.profiles.keys().collect();
        if !data.active.is_empty() && !data.profiles.contains_key(&data.active) {
            urls.insert(0, &data.active);
        }
        if !urls.is_empty() {
            list.append(&text("Manual endpoints", "heading dim"));
        }
        for url in urls {
            let name = data.profiles.get(url);
            let title = name.filter(|s| !s.is_empty()).unwrap_or(url);
            let active = *url == data.active && !page.manual.is_empty();
            let current = active && page.server == page.manual;
            if current {
                caption = title;
            }
            let (line, b) = add_row(title, url, current);
            let edit = Button::builder()
                .icon_name("document-edit-symbolic")
                .tooltip_text("Edit or test server")
                .css_classes(["flat"])
                .build();
            line.append(&edit);
            for (button, start) in [(b, true), (edit, false)] {
                if start && active {
                    select(&button, &page.manual);
                    continue;
                }
                let owner = self.clone();
                let (url, name) = (url.clone(), name.cloned());
                let (weak, parent) = (pop.downgrade(), menu.downgrade());
                button.connect_clicked(move |_| {
                    if let (Some(p), Some(parent)) = (weak.upgrade(), parent.upgrade()) {
                        p.popdown();
                        owner.open(&parent, &url, name.as_deref(), start);
                    }
                });
            }
        }
        if !data.active.is_empty() {
            list.append(&gtk::Separator::new(Horizontal));
            let (_, b) = add_row("Disconnect manual endpoint", &data.active, false);
            let tx = self.tx.clone();
            b.connect_clicked(move |_| send(&tx, "server disconnect"));
        }
        let scroll = gtk::ScrolledWindow::builder()
            .hscrollbar_policy(gtk::PolicyType::Never)
            .width_request(284)
            .max_content_height(340)
            .propagate_natural_height(true)
            .child(&list)
            .build();
        pop.set_child(Some(&scroll));
        menu.set_label(if caption.chars().count() > 25 {
            "Servers"
        } else {
            caption
        });
        menu
    }

    pub fn update(&self, tools: &mut Children<'_>, page: &Page, alert: &Label) {
        let Some(data) = &page.connection else { return };
        if let Some(reply) = &data.reply {
            if reply.status == "done" {
                if let Some(form) = self.form.take() {
                    form.dialog.force_close();
                }
            } else if let Some(form) = self.form.borrow().as_ref() {
                form.feedback(
                    &reply.message,
                    if reply.status == "error" {
                        "hot"
                    } else {
                        "gpu"
                    },
                    false,
                );
            } else if reply.status == "error" {
                alert.set_text(&reply.message);
                alert.set_visible(true);
            }
        }
        let button = tools.get("connect-server", || {
            let content = adw::ButtonContent::builder()
                .icon_name("network-server-symbolic")
                .label("Connect to server")
                .build();
            let b = Button::builder()
                .child(&content)
                .valign(Align::Center)
                .build();
            let owner = self.clone();
            b.connect_clicked(move |b| owner.open(b, "", None, false));
            b
        });
        button.set_sensitive(!data.demo);
        button.set_tooltip_text(Some(if data.demo {
            "Run without --debug to connect to a server"
        } else {
            "Connect to an LLM server"
        }));
        if page.servers.is_empty() && data.profiles.is_empty() && data.active.is_empty() {
            button.add_css_class("suggested-action");
        } else {
            button.remove_css_class("suggested-action");
            // Only replace the popover when its choices change. Avoid exposing
            // endpoint and process identifiers in GTK widget names.
            use std::hash::{DefaultHasher, Hash, Hasher};
            let mut key = DefaultHasher::new();
            (
                &page.servers,
                &data.profiles,
                &data.active,
                &page.manual,
                &page.server,
            )
                .hash(&mut key);
            tools.get(&format!("servers-{}", key.finish()), || {
                self.picker(page, data)
            });
        }
    }
}
