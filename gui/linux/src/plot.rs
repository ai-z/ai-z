// SPDX-License-Identifier: MIT
use crate::model::{Commands, Plot};
use adw::prelude::*;
use gtk::{cairo::Context, DrawingArea, GestureClick};

fn source(ctx: &Context, name: &str, alpha: f64) {
    let (light, dark) = match name {
        "cpu" => (0x1a6adb, 0x78b5ff),
        "hot" => (0xce3e4a, 0xff797a),
        "read" => (0x097fa9, 0x55c7f0),
        "write" => (0x8852c1, 0xc099ff),
        "gen" => (0xb56500, 0xf3bc5b),
        "memory" => (0x995598, 0xe393ce),
        "cursor" => (0x191919, 0xffffff),
        _ => (0x098474, 0x4cdec1),
    };
    let rgb = if adw::StyleManager::default().is_dark() {
        dark
    } else {
        light
    };
    let channel = |shift: u32| ((rgb >> shift) & 255) as f64 / 255.;
    ctx.set_source_rgba(channel(16), channel(8), channel(0), alpha);
}

fn paint(ctx: &Context, p: &Plot, name: &str, w: f64, h: f64) {
    source(ctx, name, 0.07);
    ctx.paint().ok();
    if p.bar {
        if let Some(Some(v)) = p.values.first() {
            source(ctx, name, 0.85);
            ctx.rectangle(0., 0., w * v.clamp(0., 1.), h);
            ctx.fill().ok();
        }
        return;
    }
    source(ctx, name, 0.14);
    ctx.set_line_width(1.);
    for i in 1..6 {
        let x = (w * i as f64 / 6.).floor() + 0.5;
        ctx.move_to(x, 0.);
        ctx.line_to(x, h);
    }
    ctx.stroke().ok();
    let dx = w / p.values.len().max(1) as f64;
    let y = |v: f64| (h - 2.) * (1. - v) + 1.;
    for (data, tone) in [(&p.values, name), (&p.upper, "hot")] {
        source(ctx, tone, if tone == "hot" { 0.54 } else { 0.38 });
        for (i, v) in data.iter().enumerate() {
            let Some(v) = v else { continue };
            let left = (dx * i as f64).floor();
            let right = (dx * (i + 1) as f64).ceil();
            let bottom = if std::ptr::eq(data, &p.upper) {
                p.values[i].map(y).unwrap_or(h)
            } else {
                h
            };
            if bottom > y(*v) {
                ctx.rectangle(left, y(*v), right - left, bottom - y(*v));
            }
        }
        ctx.fill().ok();
    }
    source(ctx, name, 1.);
    ctx.set_line_width(1.5);
    // Start a fresh subpath at every gap. A measured zero still has a line.
    let mut connected = false;
    for (i, v) in p.values.iter().enumerate() {
        if let Some(v) = v {
            let left = dx * i as f64;
            if connected {
                ctx.line_to(left, y(*v));
            } else {
                ctx.move_to(left, y(*v));
            }
            ctx.line_to(left + dx, y(*v));
        }
        connected = v.is_some();
    }
    ctx.stroke().ok();
    if let Some(i) = p.cursor {
        let x = ((i as f64 + 0.5) * dx).floor() + 0.5;
        source(ctx, "cursor", 1.);
        ctx.set_line_width(1.);
        ctx.move_to(x, 0.);
        ctx.line_to(x, h);
        ctx.stroke().ok();
        if let Some(Some(v)) = p.values.get(i) {
            ctx.arc(x, y(*v), 3.2, 0., std::f64::consts::TAU);
            ctx.fill().ok();
        }
    }
}

pub fn create(tx: &Commands, inspect: bool) -> DrawingArea {
    let area = DrawingArea::builder().hexpand(true).build();
    if inspect {
        area.set_cursor_from_name(Some("crosshair"));
        let click = GestureClick::new();
        let tx = tx.clone();
        click.connect_pressed(move |gesture, _, x, _| {
            let Some(widget) = gesture.widget() else {
                return;
            };
            let column = (1000. * x / widget.width().max(1) as f64).round();
            let _ = tx.send(format!("inspect {column}"));
        });
        area.add_controller(click);
    }
    area
}

pub fn update(area: &DrawingArea, plot: &Plot, color: &str) {
    let height = if plot.bar {
        8
    } else if plot.height > 0 {
        plot.height
    } else {
        44
    };
    area.set_content_height(height);
    area.set_tooltip_text((!plot.summary.is_empty()).then_some(&plot.summary));
    area.update_property(&[gtk::accessible::Property::Description(&plot.summary)]);
    let p = plot.clone();
    let name = color.to_string();
    area.set_draw_func(move |_, ctx, w, h| paint(ctx, &p, &name, w as f64, h as f64));
    area.queue_draw();
}
