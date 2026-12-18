use crate::{auth, Result};
use serde_json::{json, Value};
use x11rb::{
    connection::Connection,
    protocol::{
        randr::{self, ConnectionExt as _},
        xproto::*,
    },
    rust_connection::RustConnection,
    CURRENT_TIME, NONE,
};

pub struct Display {
    pub x: RustConnection,
    pub root: Window,
    pub cover: Window,
    pub geometry: Value,
    pub mask: u16,
    pub pointer: (i16, i16),
    pub pressed: bool,
    pub primary: bool,
    pub clock: bool,
}

impl Display {
    pub fn connect() -> Result<Self> {
        let (x, index) = x11rb::connect(None)?;
        if x.setup().roots.len() != 1 {
            return Err("use one X screen with RandR outputs".into());
        }
        let s = &x.setup().roots[index];
        let root = s.root;
        let cover = x.generate_id()?;
        x.create_window(
            s.root_depth,
            cover,
            root,
            0,
            0,
            s.width_in_pixels,
            s.height_in_pixels,
            0,
            WindowClass::INPUT_OUTPUT,
            s.root_visual,
            &CreateWindowAux::new()
                .background_pixel(s.black_pixel)
                .override_redirect(1)
                .event_mask(EventMask::VISIBILITY_CHANGE | EventMask::STRUCTURE_NOTIFY),
        )?
        .check()?;
        x.change_window_attributes(
            root,
            &ChangeWindowAttributesAux::new()
                .event_mask(EventMask::STRUCTURE_NOTIFY | EventMask::SUBSTRUCTURE_NOTIFY),
        )?
        .check()?;
        if let Ok(cookie) = x.randr_query_version(1, 5) {
            if cookie.reply().is_ok() {
                x.randr_select_input(
                    root,
                    randr::NotifyMask::SCREEN_CHANGE
                        | randr::NotifyMask::OUTPUT_CHANGE
                        | randr::NotifyMask::CRTC_CHANGE,
                )?
                .check()?;
            }
        }
        Ok(Self {
            x,
            root,
            cover,
            geometry: Value::Null,
            mask: 0,
            pointer: (0, 0),
            pressed: false,
            primary: false,
            clock: true,
        })
    }
    pub fn secure(&mut self) -> Result<()> {
        let x = &self.x;
        let buttons =
            EventMask::BUTTON_PRESS | EventMask::BUTTON_RELEASE | EventMask::POINTER_MOTION;
        for _ in 0..200 {
            // Freeze other clients just for the two grabs and the opaque map.
            x.grab_server()?.check()?;
            let pointer = x
                .grab_pointer(
                    false,
                    self.root,
                    buttons,
                    GrabMode::ASYNC,
                    GrabMode::ASYNC,
                    NONE,
                    NONE,
                    CURRENT_TIME,
                )?
                .reply()?
                .status;
            if pointer == GrabStatus::SUCCESS {
                if x.grab_keyboard(
                    false,
                    self.root,
                    CURRENT_TIME,
                    GrabMode::ASYNC,
                    GrabMode::ASYNC,
                )?
                .reply()?
                .status
                    == GrabStatus::SUCCESS
                {
                    x.map_window(self.cover)?.check()?;
                    self.raise()?;
                    let mapped = x.get_window_attributes(self.cover)?.reply()?.map_state
                        == MapState::VIEWABLE;
                    x.ungrab_server()?.check()?;
                    if !mapped {
                        return Err("cover not viewable".into());
                    }
                    return Ok(());
                }
                x.ungrab_pointer(CURRENT_TIME)?;
            }
            x.ungrab_server()?.check()?;
            std::thread::sleep(std::time::Duration::from_millis(10));
        }
        Err("another client holds an input grab".into())
    }
    pub fn raise(&self) -> Result<()> {
        self.x
            .configure_window(
                self.cover,
                &ConfigureWindowAux::new().stack_mode(StackMode::ABOVE),
            )?
            .check()?;
        Ok(())
    }
    pub fn resize(&mut self) -> Result<()> {
        let x = &self.x;
        let g = x.get_geometry(self.root)?.reply()?;
        x.configure_window(
            self.cover,
            &ConfigureWindowAux::new()
                .width(u32::from(g.width))
                .height(u32::from(g.height))
                .stack_mode(StackMode::ABOVE),
        )?
        .check()?;
        let p = x.query_pointer(self.root)?.reply()?;
        self.mask = p.mask.into();
        self.pointer = (p.root_x, p.root_y);
        let mut outputs = vec![];
        let mut primary = 0;
        let mut active = None;
        if let Ok(cookie) = x.randr_get_monitors(self.root, true) {
            if let Ok(reply) = cookie.reply() {
                for m in reply.monitors {
                    if m.width == 0 || m.height == 0 {
                        continue;
                    }
                    let name = x
                        .get_atom_name(m.name)?
                        .reply()
                        .map(|n| String::from_utf8_lossy(&n.name).into_owned())
                        .unwrap_or_default();
                    if m.primary {
                        primary = outputs.len();
                    }
                    if (0..i32::from(m.width)).contains(&(i32::from(p.root_x) - i32::from(m.x)))
                        && (0..i32::from(m.height))
                            .contains(&(i32::from(p.root_y) - i32::from(m.y)))
                    {
                        active = Some(outputs.len());
                    }
                    outputs.push(json!({"x":m.x,"y":m.y,"w":m.width,"h":m.height,"name":name}));
                }
            }
        }
        if outputs.is_empty() {
            outputs.push(json!({"x":0,"y":0,"w":g.width,"h":g.height,"name":"default"}));
        }
        self.geometry = json!({"width":g.width,"height":g.height,"outputs":outputs,"active":if self.primary{primary}else{active.unwrap_or(primary)}});
        Ok(())
    }
    pub fn arrow(&self) -> bool {
        let m = &self.geometry["outputs"][self.geometry["active"].as_u64().unwrap_or(0) as usize];
        over_arrow(m, self.pointer, self.clock)
    }
    pub fn status(&self) -> Value {
        json!({"layout":auth::layout(self.mask),"caps":self.mask&2!=0,"hover":self.arrow(),"pressed":self.pressed})
    }
}

#[test]
fn arrow_layout() {
    // Validate the reference design coordinates independently of X.
    let screen = json!({"x":-1280,"y":0,"w":1280,"h":720});
    assert!(over_arrow(&screen, (-491, 456), true));
    assert!(!over_arrow(&screen, (-640, 456), true));
    assert!(over_arrow(&screen, (-491, 360), false));
}

// Keep hit testing in the guard. Mirror the centered Panel geometry in Alpine.qml.
fn over_arrow(m: &Value, pointer: (i16, i16), clock: bool) -> bool {
    let val = |k: &str| m[k].as_f64().unwrap_or_default();
    let unit = (val("h") / 720.)
        .min(val("w") / 560.)
        .min((val("w") * val("h") / 921600.).sqrt());
    let dx = (f64::from(pointer.0) - val("x") - val("w") / 2.) / unit;
    let dy =
        (f64::from(pointer.1) - val("y") - val("h") / 2.) / unit + if clock { 360. } else { 456. };
    (129. ..=169.).contains(&dx) && (436. ..=476.).contains(&dy)
}
