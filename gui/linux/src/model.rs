// SPDX-License-Identifier: MIT
use serde::Deserialize;
use std::ffi::{c_char, c_void, CStr, CString};
use std::sync::mpsc::{Receiver, RecvTimeoutError, Sender, SyncSender};
use std::time::Duration;

pub type Commands = Sender<String>;
pub type Actions = Vec<[String; 2]>;

#[derive(Default, Deserialize)]
#[serde(default)]
pub struct Page {
    pub page: String,
    pub title: String,
    pub message: String,
    pub clipboard: String,
    pub status: String,
    pub tick: u64,
    pub reveal: bool,
    pub gpus: Vec<String>,
    pub gpu: u32,
    pub preset: Option<u32>,
    pub connection: Option<Connection>,
    pub servers: Actions,
    pub server: String,
    pub manual: String,
    pub query: Option<String>,
    pub configure: bool,
    pub picker: bool,
    pub tools: Actions,
    pub root: Node,
}

#[derive(Default, Deserialize)]
#[serde(default)]
pub struct Node {
    pub kind: String,
    pub title: String,
    pub detail: String,
    pub value: String,
    pub extra: String,
    pub color: String,
    pub action: String,
    pub selected: bool,
    pub editing: bool,
    pub folded: bool,
    pub tools: Actions,
    pub fields: Vec<[String; 2]>,
    pub plot: Option<Plot>,
    pub columns: Vec<String>,
    pub sort: Vec<String>,
    pub rows: Vec<Vec<String>>,
    pub links: Vec<Vec<String>>,
    pub recent: usize,
    pub highlight: Option<usize>,
    pub children: Vec<Node>,
}

#[derive(Clone, Default, Deserialize)]
#[serde(default)]
pub struct Plot {
    pub summary: String,
    pub height: i32,
    pub inspect: bool,
    pub bar: bool,
    pub values: Vec<Option<f64>>,
    pub upper: Vec<Option<f64>>,
    pub cursor: Option<usize>,
}

extern "C" {
    fn aiz_gui_create(abi: u32, debug: bool) -> *mut c_void;
    fn aiz_gui_update(engine: *mut c_void, command: *const c_char) -> *const c_char;
    fn aiz_gui_destroy(engine: *mut c_void);
}

struct Engine(*mut c_void);

impl Drop for Engine {
    fn drop(&mut self) {
        // This worker is the sole owner of a successfully created handle.
        unsafe { aiz_gui_destroy(self.0) }
    }
}

pub fn worker(debug: bool, commands: Receiver<String>, pages: SyncSender<Result<Page, String>>) {
    let ptr = unsafe { aiz_gui_create(1, debug) };
    if ptr.is_null() {
        let _ = pages.send(Err("Could not start the AI-Z collectors.".into()));
        return;
    }
    let engine = Engine(ptr);
    loop {
        let command = match commands.recv_timeout(Duration::from_millis(50)) {
            Ok(cmd) if cmd == "quit" => break,
            Ok(cmd) => cmd,
            Err(RecvTimeoutError::Timeout) => String::new(),
            Err(RecvTimeoutError::Disconnected) => break,
        };
        let Ok(input) = CString::new(command) else {
            continue;
        };
        // The bridge owns the response until the next call. Deserialize it
        // here so no borrowed pointer or GTK object crosses threads.
        let data = unsafe { aiz_gui_update(engine.0, input.as_ptr()) };
        if data.is_null() {
            continue;
        }
        let bytes = unsafe { CStr::from_ptr(data) }.to_bytes();
        let frame =
            serde_json::from_slice(bytes).map_err(|err| format!("Dashboard data error: {err}"));
        if pages.send(frame).is_err() {
            break;
        }
    }
}

#[derive(Clone, Default, Deserialize, PartialEq)]
#[serde(default)]
pub struct Connection {
    pub active: String,
    pub profiles: std::collections::BTreeMap<String, String>,
    pub demo: bool,
    pub reply: Option<Reply>,
}

#[derive(Clone, Deserialize, PartialEq)]
pub struct Reply {
    pub status: String,
    pub message: String,
}
