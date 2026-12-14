//! Desktop commands are fixed strings. No window titles or status data become commands.
use super::*;
use noili3::cairo::{Context, Format, ImageSurface};

pub const MENUS: &[(&str, &[(&str, &str)])] = &[
    (
        "File",
        &[
            ("New Terminal", "exec i3-sensible-terminal"),
            (
                "Open Home Folder",
                "exec --no-startup-id xdg-open \"$HOME\"",
            ),
        ],
    ),
    (
        "Edit",
        &[
            ("Move Left", "move left"),
            ("Move Right", "move right"),
            ("Move Up", "move up"),
            ("Move Down", "move down"),
            ("Split Horizontally", "split h"),
            ("Split Vertically", "split v"),
        ],
    ),
    (
        "View",
        &[
            ("Toggle Full Screen", "fullscreen toggle"),
            ("Tabbed Layout", "layout tabbed"),
            ("Stacked Layout", "layout stacking"),
            ("Split Layout", "layout toggle split"),
        ],
    ),
    (
        "Go",
        &[
            ("Next Workspace", "workspace next_on_output"),
            ("Previous Workspace", "workspace prev_on_output"),
            ("Last Workspace", "workspace back_and_forth"),
            ("Next Display", "focus output next"),
        ],
    ),
    (
        "Window",
        &[
            ("Toggle Floating", "floating toggle"),
            ("Focus Parent", "focus parent"),
            ("Focus Child", "focus child"),
            ("Show Scratchpad", "scratchpad show"),
            ("Move to Scratchpad", "move scratchpad"),
        ],
    ),
    (
        "Help",
        &[
            (
                "i3 User Guide",
                "exec --no-startup-id xdg-open https://i3wm.org/docs/userguide.html",
            ),
            (
                "i3 Documentation",
                "exec --no-startup-id xdg-open https://i3wm.org/docs/",
            ),
        ],
    ),
];
pub const ALL: usize = MENUS.len();
const WIDTH: u16 = 214;
const ROW: i16 = 28;
const PAD: i16 = 5;

pub struct Popup {
    window: u32,
    scale: f64,
    pub owner: u32,
    pub index: usize,
    selected: Option<usize>,
}
impl Popup {
    fn len(&self) -> usize {
        MENUS.get(self.index).map_or(ALL, |m| m.1.len())
    }
    fn row(&self, x: i16, y: i16) -> Option<usize> {
        let y = y as f64 / self.scale;
        if x < 0 || x >= self.width() as i16 || y < PAD as f64 {
            return None;
        }
        let i = ((y - PAD as f64) / ROW as f64) as usize;
        (i < self.len()).then_some(i)
    }
    pub fn open(
        x: &X,
        screen: &Screen,
        b: &Dock,
        index: usize,
        left: f64,
        top: bool,
    ) -> Result<Option<Self>> {
        let pos = x.translate_coordinates(b.id, screen.root, 0, 0)?.reply()?;
        let win = x.generate_id()?;
        let menu = Self {
            window: win,
            scale: b.dpi_scale,
            owner: b.id,
            index,
            selected: None,
        };
        let height = menu.height();
        let px = (pos.dst_x as i32
            + b.p.margin as i32
            + (left * b.p.height as f64 / view::HEIGHT) as i32)
            .clamp(
                0,
                screen.width_in_pixels.saturating_sub(menu.width()) as i32,
            );
        let py = if top {
            pos.dst_y as i32 + b.h as i32
        } else {
            pos.dst_y as i32 - height as i32
        };
        x.create_window(
            COPY_DEPTH_FROM_PARENT,
            win,
            screen.root,
            px as i16,
            py as i16,
            menu.width(),
            height,
            0,
            WindowClass::INPUT_OUTPUT,
            0,
            &CreateWindowAux::new()
                .background_pixel(0x202038)
                .override_redirect(1)
                .event_mask(EventMask::EXPOSURE),
        )?
        .check()?;
        x.map_window(win)?;
        let grab = x
            .grab_pointer(
                false,
                win,
                EventMask::BUTTON_PRESS | EventMask::POINTER_MOTION,
                GrabMode::ASYNC,
                GrabMode::ASYNC,
                0u32,
                0u32,
                0u32,
            )?
            .reply()?;
        if grab.status != GrabStatus::SUCCESS
            || x.grab_keyboard(false, win, 0u32, GrabMode::ASYNC, GrabMode::ASYNC)?
                .reply()?
                .status
                != GrabStatus::SUCCESS
        {
            x.destroy_window(win)?;
            x.flush()?;
            return Ok(None);
        }
        Ok(Some(menu))
    }
    fn width(&self) -> u16 {
        (WIDTH as f64 * self.scale).round() as u16
    }
    fn height(&self) -> u16 {
        ((2 * PAD + ROW * self.len() as i16) as f64 * self.scale).round() as u16
    }
    pub fn close(self, x: &X) -> Result<()> {
        // Destroying the grab window releases both grabs, including on disconnect.
        x.destroy_window(self.window)?;
        x.flush()?;
        Ok(())
    }
    pub fn paint(&self, x: &X, screen: &Screen, gc: u32) -> Result<()> {
        let h = self.height();
        let mut surface = ImageSurface::create(Format::Rgb24, self.width().into(), h.into())?;
        let c = Context::new(&surface)?;
        c.scale(self.scale, self.scale);
        c.set_source_rgb(0.12, 0.12, 0.21);
        c.paint()?;
        c.set_source_rgba(1., 1., 1., 0.2);
        c.rectangle(0.5, 0.5, WIDTH as f64 - 1., h as f64 / self.scale - 1.);
        c.stroke()?;
        for i in 0..self.len() {
            let y = (PAD + i as i16 * ROW) as f64;
            if self.selected == Some(i) {
                noili3::rect(&c, 5., y, WIDTH as f64 - 10., ROW as f64, 5.);
                c.set_source_rgb(0.24, 0.36, 0.8);
                c.fill()?;
            }
            let title = if self.index == ALL {
                MENUS[i].0
            } else {
                MENUS[self.index].1[i].0
            };
            c.save()?;
            c.translate(0., y + ROW as f64 / 2.);
            c.set_source_rgb(1., 1., 1.);
            view::label(&c, title, 15., false, 14.)?;
            c.restore()?;
        }
        drop(c);
        upload(x, self.window, gc, screen.root_depth, &mut surface)?;
        x.flush()?;
        Ok(())
    }
    pub fn event(&mut self, x: &X, e: &Event) -> Result<Choice> {
        let n = self.len();
        match e {
            Event::MotionNotify(m) if m.event == self.window => {
                let next = self.row(m.event_x, m.event_y);
                if self.selected == next {
                    return Ok(Choice::Ignore);
                }
                self.selected = next;
                return Ok(Choice::Paint);
            }
            Event::Expose(e) if e.window == self.window => return Ok(Choice::Paint),
            Event::ButtonPress(b) if b.event == self.window => {
                if b.detail != 1 {
                    return Ok(Choice::Close);
                }
                self.selected = self.row(b.event_x, b.event_y);
            }
            Event::KeyPress(k) if k.event == self.window => {
                let map = x.get_keyboard_mapping(k.detail, 1)?.reply()?;
                match map.keysyms.first().copied() {
                    Some(0xff1b) => return Ok(Choice::Close),
                    Some(0xff52) => {
                        self.selected = Some(self.selected.map_or(n - 1, |i| (i + n - 1) % n));
                        return Ok(Choice::Paint);
                    }
                    Some(0xff54) => {
                        self.selected = Some(self.selected.map_or(0, |i| (i + 1) % n));
                        return Ok(Choice::Paint);
                    }
                    Some(0xff0d | 0xff8d) => {}
                    _ => return Ok(Choice::Ignore),
                }
            }
            _ => return Ok(Choice::Pass),
        }
        Ok(match self.selected {
            None => Choice::Close,
            Some(i) if self.index == ALL => Choice::Submenu(i),
            Some(i) => Choice::Run(MENUS[self.index].1[i].1),
        })
    }
}
pub enum Choice {
    Pass,
    Ignore,
    Paint,
    Close,
    Run(&'static str),
    Submenu(usize),
}
