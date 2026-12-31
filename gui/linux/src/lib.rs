// SPDX-License-Identifier: MIT
mod appearance;
mod model;
mod plot;
mod servers;
mod smoke;
mod widgets;

use adw::prelude::*;
use gtk::{gdk, gio, glib, Align, Box as Container, Button, Label, Orientation::*, ScrolledWindow};
use model::{Commands, Page};
use std::{
    cell::{Cell, RefCell},
    rc::Rc,
    sync::mpsc,
    time::Duration,
};
use widgets::{send, text, Children};

const PAGES: [(&str, &str, &str); 12] = [
    ("1", "System Overview", "view-dual"),
    ("2", "Timelines", "view-continuous"),
    ("3", "DMON", "view-list"),
    ("4", "Custom", "view-grid"),
    ("6", "LLM", "chat-message-new"),
    ("7", "Memory Map", "view-paged"),
    ("F5", "Processes", "view-list-bullet"),
    ("F4", "Config", "preferences-system"),
    ("F1", "Help", "help-contents"),
    ("F2", "Hardware", "computer"),
    ("F3", "Benchmarks", "system-run"),
    ("F10", "Quit", "application-exit"),
];

fn shortcut(page: &str, key: &str) -> Option<&'static str> {
    let command = match (page, key) {
        ("F3", "1") => "suite",
        ("F3", "2") => "report",
        ("F5", "1" | "n" | "N") => "name",
        ("F5", "2") => "cpu",
        ("F5", "3") => "gpu-sort",
        ("F5", "4" | "m" | "M") => "ram",
        ("F5", "5" | "v" | "V") => "vram",
        ("F5", "g" | "G" | "o" | "O") => "filter",
        ("F5", "p" | "P") => "pin",
        ("F5", "slash") | ("4", "i" | "I") => "focus",
        ("F4" | "settings", "s" | "S") => "save",
        ("F4" | "settings", "d" | "D") => "defaults",
        ("F4" | "4", "p" | "P") => "copy",
        ("F4" | "settings" | "F3", "Tab") => "next",
        (_, "Tab") => "gpu",
        (_, "F10" | "q" | "Q") => "quit",
        ("1", "Escape") => "quit",
        (_, "Escape" | "BackSpace") => "back",
        (_, "Return" | "KP_Enter") => "enter",
        (_, "space") => "space",
        (_, "Up" | "k") => "up",
        (_, "Down" | "j") => "down",
        (_, "Left" | "h") => "left",
        (_, "Right" | "l") => "right",
        (_, "Page_Up") => "pgup",
        (_, "Page_Down") => "pgdn",
        (_, "t" | "T") => "preset",
        (_, "m" | "M") => "meters",
        (_, "v" | "V") => "configure",
        (_, "bracketleft") => "out",
        (_, "bracketright") => "in",
        (_, "0") => "reset",
        (_, "plus" | "equal") => "faster",
        (_, "minus" | "underscore") => "slower",
        (_, "r" | "R") => "refresh",
        (_, "d" | "D") => "details",
        (_, "L") => "6",
        (_, "5") => "5",
        (_, "p" | "P") => "F5",
        (_, "w" | "W") => "F2",
        (_, "b" | "B") => "F3",
        (_, "c" | "C") => "F4",
        (_, "question") => "F1",
        _ => return PAGES.iter().find(|p| p.0 == key).map(|p| p.0),
    };
    Some(command)
}

fn icon(name: &str) -> gtk::Image {
    gtk::Image::from_icon_name(&format!("{name}-symbolic"))
}

fn handle(widget: &Container) -> gtk::WindowHandle {
    let w = gtk::WindowHandle::new();
    w.set_child(Some(widget));
    w
}

fn sidebar(
    window: &adw::ApplicationWindow,
    tx: &Commands,
    smoke: bool,
) -> (Container, Vec<Button>) {
    let side = Container::new(Vertical, 0);
    side.add_css_class("sidebar");
    side.set_width_request(226);
    side.set_hexpand(false);
    let bar = Container::new(Horizontal, 6);
    bar.add_css_class("hbar");
    let logo = gdk::Texture::from_bytes(&glib::Bytes::from_static(include_bytes!(
        "../../../assets/logo.png"
    )))
    .expect("AI-Z application icon");
    let image = gtk::Image::from_paintable(Some(&logo));
    image.set_pixel_size(26);
    bar.append(&image);
    // A local build has no desktop file or installed icon theme yet.
    window.connect_realize(move |w| {
        if let Some(surface) = w
            .surface()
            .and_then(|s| s.dynamic_cast::<gdk::Toplevel>().ok())
        {
            surface.set_icon_list(std::slice::from_ref(&logo));
        }
    });
    bar.append(&text("AI-Z", "section"));
    bar.append(&text("Experimental", "dim subtle"));
    let spacer = Container::new(Horizontal, 0);
    spacer.set_hexpand(true);
    bar.append(&spacer);
    let menu = gio::Menu::new();
    menu.append_section(Some("Appearance"), &appearance::install(window, smoke));
    let actions = gio::Menu::new();
    for (action, name, key) in [
        ("config", "Config", "F4"),
        ("help", "Help", "F1"),
        ("quit", "Quit", "F10"),
    ] {
        let item = gio::SimpleAction::new(action, None);
        let tx = tx.clone();
        let weak = window.downgrade();
        item.connect_activate(move |_, _| {
            if key == "F10" {
                if let Some(w) = weak.upgrade() {
                    w.close();
                }
            } else {
                send(&tx, key);
            }
        });
        window.add_action(&item);
        actions.append(Some(name), Some(&format!("win.{action}")));
    }
    menu.append_section(None, &actions);
    bar.append(
        &gtk::MenuButton::builder()
            .icon_name("open-menu-symbolic")
            .tooltip_text("Main menu")
            .menu_model(&menu)
            .valign(Align::Center)
            .css_classes(["flat"])
            .build(),
    );
    side.append(&handle(&bar));
    let nav = Container::new(Vertical, 2);
    nav.add_css_class("nav");
    let mut buttons = vec![];
    for (key, name, symbol) in PAGES {
        if key == "F5" {
            let sep = gtk::Separator::new(Horizontal);
            sep.add_css_class("split");
            nav.append(&sep);
        }
        if key == "F10" {
            let spacer = Container::new(Vertical, 0);
            spacer.set_vexpand(true);
            nav.append(&spacer);
        }
        let line = Container::new(Horizontal, 11);
        line.append(&icon(symbol));
        let title = text(name, "");
        title.set_hexpand(true);
        line.append(&title);
        let hint = text(key, "key");
        hint.set_xalign(0.5);
        line.append(&hint);
        let b = Button::builder().child(&line).css_classes(["flat"]).build();
        let tx = tx.clone();
        let weak = window.downgrade();
        b.connect_clicked(move |_| {
            if key == "F10" {
                if let Some(w) = weak.upgrade() {
                    w.close();
                }
            } else {
                send(&tx, key);
            }
        });
        nav.append(&b);
        buttons.push(b);
    }
    side.append(
        &ScrolledWindow::builder()
            .hscrollbar_policy(gtk::PolicyType::Never)
            .vexpand(true)
            .child(&nav)
            .build(),
    );
    (side, buttons)
}

struct View {
    nav: Vec<Button>,
    servers: servers::Servers,
    title: Label,
    controls: Container,
    toolbar: Container,
    toolbar_scroll: ScrolledWindow,
    body: Container,
    scroller: ScrolledWindow,
    entry: gtk::Entry,
    import: Button,
    alert: Label,
    current: RefCell<String>,
    tx: Commands,
}

impl View {
    fn update(&self, frame: &Page, window: &adw::ApplicationWindow) {
        let tx = &self.tx;
        let page = &frame.page;
        let changed = *self.current.borrow() != *page;
        if changed {
            self.current.replace(page.clone());
            self.scroller.vadjustment().set_value(0.);
            self.entry.set_text(frame.query.as_deref().unwrap_or(""));
            self.entry.set_placeholder_text(Some(if frame.picker {
                "Local JSON path or HTTPS URL"
            } else {
                "Search processes"
            }));
            self.scroller.grab_focus();
        }
        if frame.query.as_ref().is_some_and(|q| q.is_empty())
            && !self.entry.has_focus()
            && !self.entry.text().is_empty()
            && !GtkWindowExt::focus(window).is_some_and(|w| w.is_ancestor(&self.entry))
        {
            self.entry.set_text("");
        }
        self.entry
            .set_visible(frame.picker || frame.query.is_some());
        self.import.set_visible(frame.picker);
        let mut title = "Configure this view";
        for ((key, name, _), button) in PAGES.iter().zip(&self.nav) {
            if key == page {
                title = name;
                button.add_css_class("current");
            } else {
                button.remove_css_class("current");
            }
        }
        self.title.set_text(if frame.title.is_empty() {
            title
        } else {
            &frame.title
        });
        self.alert.set_text(&frame.message);
        self.alert.set_visible(!frame.message.is_empty());
        if !frame.clipboard.is_empty() {
            window.clipboard().set_text(&frame.clipboard);
        }
        let mut controls = Children::new(&self.controls, tx);
        let menu =
            |controls: &mut Children<'_>, caption: &str, items: Vec<String>, action: &str| {
                let key = format!("{}-{:?}", action, items);
                let choice = controls.get(&key, || {
                    let pop = gtk::Popover::new();
                    let list = Container::new(Vertical, 2);
                    for (i, label) in items.iter().enumerate() {
                        let b = Button::with_label(label);
                        b.add_css_class("flat");
                        let tx = tx.clone();
                        let command = format!("{action} {i}");
                        let weak = pop.downgrade();
                        b.connect_clicked(move |_| {
                            if let Some(p) = weak.upgrade() {
                                p.popdown();
                            }
                            send(&tx, &command);
                        });
                        list.append(&b);
                    }
                    pop.set_child(Some(&list));
                    gtk::MenuButton::builder()
                        .popover(&pop)
                        .always_show_arrow(true)
                        .valign(Align::Center)
                        .build()
                });
                choice.set_label(caption);
            };
        if let Some(mode) = frame.preset {
            let names = ["Activity", "Saved", "Inference", "Training", "Thermal"];
            menu(
                &mut controls,
                names[mode as usize],
                names.map(String::from).to_vec(),
                "mode",
            );
        }
        if !frame.gpus.is_empty() {
            let mut names = vec!["All GPUs".to_string()];
            names.extend(
                frame
                    .gpus
                    .iter()
                    .enumerate()
                    .map(|(i, name)| format!("GPU {i}   {name}")),
            );
            let caption = if frame.gpu == 0 {
                "All GPUs".into()
            } else {
                format!("GPU {}", frame.gpu - 1)
            };
            menu(&mut controls, &caption, names, "device");
        }
        if frame.configure {
            let caption = if self.scroller.width() > 780 {
                "Configure this view   V"
            } else {
                "Configure"
            };
            controls.button(caption, "configure", "");
        }
        let mut toolbar = Children::new(&self.toolbar, tx);
        self.servers.update(&mut toolbar, frame, &self.alert);
        let inline = page == "F2" && self.scroller.width() >= 520;
        let tools = if inline { &mut controls } else { &mut toolbar };
        if inline && !frame.status.is_empty() {
            let spinner = tools.get("progress", || {
                gtk::Spinner::builder().spinning(true).build()
            });
            spinner.set_tooltip_text(Some(&frame.status));
        }
        tools.tools(&frame.tools);
        if !inline && !frame.status.is_empty() {
            let l = tools.label(&frame.status, "dim", true);
            l.set_ellipsize(gtk::pango::EllipsizeMode::End);
        }
        self.toolbar_scroll.set_visible(
            !inline
                && (frame.connection.is_some()
                    || !frame.tools.is_empty()
                    || !frame.status.is_empty()),
        );
        let mut body = Children::new(&self.body, tx);
        body.node(&frame.root, self.scroller.width() < 690);
        if frame.reveal {
            // Keep keyboard selection visible without pulling a manually
            // scrolled dashboard back to the selected row on every poll.
            if let Some(item) = widgets::find_widget(self.body.upcast_ref(), |widget| {
                widget.has_css_class("selected") || widget.has_css_class("recent")
            }) {
                let body = self.body.clone();
                let y = self.scroller.vadjustment();
                glib::idle_add_local_once(move || {
                    if let Some(bounds) = item.compute_bounds(&body) {
                        let top = bounds.y() as f64;
                        let height = (bounds.height() as f64).min(y.page_size());
                        y.clamp_page(top, top + height);
                    }
                });
            }
        }
    }
}

fn build(
    app: &adw::Application,
    tx: Commands,
    rx: mpsc::Receiver<Result<Page, String>>,
    debug: bool,
    smoke: bool,
    passed: Rc<Cell<bool>>,
) {
    let window = adw::ApplicationWindow::builder()
        .application(app)
        .title("AI-Z (Experimental)")
        .icon_name("org.ai_z.AIZ")
        .default_width(1440)
        .default_height(884)
        .build();
    let root = Container::new(Horizontal, 0);
    let (side, nav) = sidebar(&window, &tx, smoke);
    let separator = gtk::Separator::new(Vertical);
    root.append(&side);
    root.append(&separator);
    let main = Container::new(Vertical, 0);
    main.set_hexpand(true);
    root.append(&main);
    let bar = Container::new(Horizontal, 8);
    bar.add_css_class("hbar");
    let toggle = Button::builder()
        .icon_name("sidebar-show-symbolic")
        .valign(Align::Center)
        .tooltip_text("Toggle sidebar")
        .css_classes(["flat"])
        .build();
    let sidebar = side.clone();
    toggle.connect_clicked(move |_| sidebar.set_visible(!sidebar.get_visible()));
    side.bind_property("visible", &separator, "visible")
        .sync_create()
        .build();
    bar.append(&toggle);
    let title = text("System Overview", "section");
    title.set_hexpand(true);
    title.set_ellipsize(gtk::pango::EllipsizeMode::End);
    bar.append(&title);
    if debug {
        bar.append(&text("Simulated", "dim subtle"));
    }
    let controls = Container::new(Horizontal, 8);
    bar.append(&controls);
    bar.append(&gtk::WindowControls::new(gtk::PackType::End));
    main.append(&handle(&bar));
    let toolbar = Container::new(Horizontal, 7);
    toolbar.add_css_class("switcher");
    let toolbar_scroll = ScrolledWindow::builder()
        .min_content_height(40)
        .vscrollbar_policy(gtk::PolicyType::Never)
        .hscrollbar_policy(gtk::PolicyType::Automatic)
        .child(&toolbar)
        .build();
    toolbar_scroll.set_visible(false);
    main.append(&toolbar_scroll);
    let input = Container::new(Horizontal, 8);
    input.add_css_class("switcher");
    let entry = gtk::Entry::builder().hexpand(true).build();
    let import = Button::with_label("Import");
    input.append(&entry);
    input.append(&import);
    entry.set_visible(false);
    entry
        .bind_property("visible", &input, "visible")
        .sync_create()
        .build();
    main.append(&input);
    let alert = text("", "subtle");
    alert.set_wrap(true);
    alert.set_selectable(true);
    main.append(&alert);
    let body = Container::new(Vertical, 10);
    body.add_css_class("body");
    body.append(&text("Starting collectors…", "dim"));
    let scroller = ScrolledWindow::builder()
        .vexpand(true)
        .child(&body)
        .focusable(true)
        .build();
    main.append(&scroller);
    window.set_content(Some(&root));
    let view = Rc::new(View {
        nav,
        servers: servers::Servers::new(&tx),
        title,
        controls,
        toolbar,
        toolbar_scroll,
        body,
        scroller,
        entry,
        import,
        alert,
        current: RefCell::new(String::new()),
        tx: tx.clone(),
    });
    let weak_view = Rc::downgrade(&view);
    view.entry.connect_changed(move |e| {
        if let Some(v) = weak_view.upgrade() {
            if *v.current.borrow() == "F5" {
                send(&v.tx, &format!("query {}", e.text()));
            }
        }
    });
    let weak_view = Rc::downgrade(&view);
    view.entry.connect_activate(move |e| {
        if let Some(v) = weak_view.upgrade() {
            if v.import.is_visible() {
                send(&v.tx, &format!("import {}", e.text()));
            }
            v.scroller.grab_focus();
        }
    });
    let e = view.entry.clone();
    view.import.connect_clicked(move |_| {
        e.emit_activate();
    });
    let keys = gtk::EventControllerKey::new();
    keys.set_propagation_phase(gtk::PropagationPhase::Capture);
    let weak = window.downgrade();
    let v = view.clone();
    keys.connect_key_pressed(move |_, key, _, mods| {
        let Some(w) = weak.upgrade() else {
            return glib::Propagation::Proceed;
        };
        let Some(name) = key.name() else {
            return glib::Propagation::Proceed;
        };
        if let Some(dialog) = w.visible_dialog() {
            if key == gdk::Key::Escape && v.servers.cancel_pending(&dialog) {
                return glib::Propagation::Stop;
            }
            return glib::Propagation::Proceed;
        }
        if GtkWindowExt::focus(&w)
            .is_some_and(|f| f.ancestor(gtk::Popover::static_type()).is_some())
        {
            return glib::Propagation::Proceed;
        }
        if GtkWindowExt::focus(&w).is_some_and(|f| f == v.entry || f.is_ancestor(&v.entry)) {
            if key == gdk::Key::Escape {
                v.scroller.grab_focus();
                return glib::Propagation::Stop;
            }
            return glib::Propagation::Proceed;
        }
        if mods.intersects(
            gdk::ModifierType::CONTROL_MASK
                | gdk::ModifierType::ALT_MASK
                | gdk::ModifierType::SUPER_MASK,
        ) {
            return glib::Propagation::Proceed;
        }
        let current = v.current.borrow();
        if current.as_str() == "3" && matches!(name.as_str(), "Right" | "Left") {
            if let Some(scroll) =
                widgets::find_widget(v.body.upcast_ref(), |w| w.is::<ScrolledWindow>())
                    .and_then(|w| w.downcast::<ScrolledWindow>().ok())
            {
                let x = scroll.hadjustment();
                let step = if key == gdk::Key::Left { -100. } else { 100. };
                x.set_value(x.value() + step);
            }
            return glib::Propagation::Stop;
        }
        if matches!(current.as_str(), "1" | "F1" | "6" | "7")
            && matches!(name.as_str(), "Up" | "Down")
        {
            let direction = if key == gdk::Key::Up {
                gtk::ScrollType::StepUp
            } else {
                gtk::ScrollType::StepDown
            };
            v.scroller.emit_scroll_child(direction, false);
            return glib::Propagation::Stop;
        }
        if matches!(name.as_str(), "Page_Up" | "Page_Down")
            && !matches!(current.as_str(), "3" | "F5")
        {
            return glib::Propagation::Proceed;
        }
        match shortcut(&current, &name) {
            Some("quit") => w.close(),
            Some("focus") => {
                v.entry.grab_focus();
            }
            Some(action) => send(&v.tx, action),
            None => return glib::Propagation::Proceed,
        }
        glib::Propagation::Stop
    });
    window.add_controller(keys);
    if smoke {
        window.set_size_request(1440, 884);
    }
    window.present();
    let mut last_width = 0;
    let mut compact = false;
    let mut test = smoke.then(smoke::Test::new);
    let weak = window.downgrade();
    let updates = glib::timeout_add_local(Duration::from_millis(32), move || {
        let Some(w) = weak.upgrade() else {
            return glib::ControlFlow::Continue;
        };
        let now_compact = w.width() < 920;
        if now_compact != compact {
            compact = now_compact;
            side.set_visible(!compact);
        }
        let width = view.scroller.width();
        if width > 0 && (last_width - width).abs() > 20 {
            send(&tx, &format!("width {}", width - 32));
            last_width = width;
        }
        if let Some(test) = &mut test {
            if let Some(success) = test.advance(&tx, &w) {
                passed.set(success);
                w.close();
                return glib::ControlFlow::Continue;
            }
        }
        match rx.try_recv() {
            Ok(Ok(frame)) => {
                if let Some(test) = &mut test {
                    test.observe(&frame);
                }
                view.update(&frame, &w);
            }
            Ok(Err(err)) => {
                eprintln!("{err}");
                view.alert.set_text(&err);
                view.alert.set_visible(true);
            }
            Err(mpsc::TryRecvError::Disconnected) => {
                view.alert.set_text("Collectors stopped");
                view.alert.set_visible(true);
            }
            _ => {}
        }
        glib::ControlFlow::Continue
    });
    let updates = RefCell::new(Some(updates));
    app.connect_shutdown(move |_| {
        if let Some(source) = updates.take() {
            source.remove();
        }
    });
}

#[no_mangle]
pub extern "C" fn aiz_gui_main(debug: bool, smoke: bool) -> i32 {
    let app = adw::Application::builder()
        .application_id("org.ai_z.AIZ")
        .flags(gio::ApplicationFlags::NON_UNIQUE)
        .build();
    let (tx, commands) = mpsc::channel();
    let (pages, rx) = mpsc::sync_channel(1);
    let channels = RefCell::new(Some((commands, pages, rx)));
    let worker = Rc::new(RefCell::new(None));
    let handle = worker.clone();
    let passed = Rc::new(Cell::new(!smoke));
    let result = passed.clone();
    let sender = tx.clone();
    app.connect_activate(move |app| {
        let Some((commands, pages, rx)) = channels.take() else {
            return;
        };
        handle.replace(Some(std::thread::spawn(move || {
            model::worker(debug, commands, pages)
        })));
        let styles = gtk::CssProvider::new();
        styles.load_from_string(include_str!("style.css"));
        gtk::style_context_add_provider_for_display(
            &gdk::Display::default().unwrap(),
            &styles,
            gtk::STYLE_PROVIDER_PRIORITY_APPLICATION,
        );
        build(app, sender.clone(), rx, debug, smoke, result.clone());
    });
    let status = app.run_with_args(&["ai-z-gui"]);
    send(&tx, "quit");
    if worker.take().is_some_and(|thread| thread.join().is_err()) || !passed.get() {
        1
    } else {
        i32::from(status)
    }
}
