use std::{cell::Cell, ffi::c_void};

use windows::{
    core::{w, PCWSTR},
    Win32::{
        Foundation::{HWND, HINSTANCE, LPARAM, LRESULT, WPARAM},
        Graphics::Gdi::{CreateFontW, DeleteObject, DEFAULT_CHARSET, CLEARTYPE_QUALITY, CLIP_DEFAULT_PRECIS, OUT_DEFAULT_PRECIS, FW_SEMIBOLD},
        System::LibraryLoader::GetModuleHandleW,
        UI::{
            Controls::{SetWindowTheme, EM_SETCUEBANNER},
            Input::KeyboardAndMouse::{GetKeyState, SetFocus},
            Shell::{DefSubclassProc, RemoveWindowSubclass, SetWindowSubclass},
            WindowsAndMessaging::{
                CreateWindowExW, DestroyWindow, GetWindowTextLengthW, GetWindowTextW, MoveWindow,
                SendMessageW, SetWindowTextW, BS_FLAT, BS_PUSHBUTTON, WM_COMMAND, WM_KEYDOWN, WM_SETFONT, WS_CHILD, WS_TABSTOP,
                WS_VISIBLE,
            },
        },
    },
};
use winit::{dpi::PhysicalSize, event_loop::EventLoopProxy};

use crate::Action;

const BAR_HEIGHT: i32 = 60;
const ID_BACK: usize = 1001;
const ID_FORWARD: usize = 1002;
const ID_HOME: usize = 1003;
const ID_RELOAD: usize = 1004;
const ID_ADDRESS: usize = 1005;
const ID_GO: usize = 1006;
const PARENT_SUBCLASS: usize = 1;
const EDIT_SUBCLASS: usize = 2;
const VK_RETURN: usize = 0x0D;
const VK_L: usize = 0x4C;
const VK_CONTROL: i32 = 0x11;

struct UiState {
    proxy: EventLoopProxy<Action>,
    address: Cell<HWND>,
}

pub(crate) struct NativeUi {
    parent: HWND,
    background: HWND,
    brand: HWND,
    buttons: [HWND; 4],
    address: HWND,
    go: HWND,
    font: windows::Win32::Graphics::Gdi::HFONT,
    state: Box<UiState>,
}

impl NativeUi {
    pub(crate) unsafe fn new(parent: HWND, proxy: EventLoopProxy<Action>, width: u32) -> Self {
        let module = GetModuleHandleW(None).expect("Could not load the app module");
        let instance = HINSTANCE(module.0);
        let background = create_child(parent, instance, w!("STATIC"), w!(""), 0x80000000 | 0x00000006, 0, 0, width as i32, BAR_HEIGHT, 0);
        let brand = create_child(parent, instance, w!("STATIC"), w!("X"), 0x50000000, 14, 11, 34, 36, 0);
        let back = create_button(parent, instance, w!("‹"), ID_BACK);
        let forward = create_button(parent, instance, w!("›"), ID_FORWARD);
        let home = create_button(parent, instance, w!("⌂"), ID_HOME);
        let reload = create_button(parent, instance, w!("↻"), ID_RELOAD);
        let address = create_child(parent, instance, w!("EDIT"), w!(""), 0x50000000 | 0x0080, 206, 12, 400, 34, ID_ADDRESS);
        let go = create_button(parent, instance, w!("Go"), ID_GO);
        let font = CreateFontW(-19, 0, 0, 0, FW_SEMIBOLD.0 as i32, 0, 0, 0, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, 0x02 | 0x20, w!("Segoe UI"));

        for control in [brand, back, forward, home, reload, address, go] {
            let _ = SendMessageW(control, WM_SETFONT, Some(WPARAM(font.0 as usize)), Some(LPARAM(1)));
            let _ = SetWindowTheme(control, w!("Explorer"), PCWSTR::null());
        }
        let cue: Vec<u16> = "Search or enter an address\0".encode_utf16().collect();
        let _ = SendMessageW(address, EM_SETCUEBANNER, Some(WPARAM(1)), Some(LPARAM(cue.as_ptr() as isize)));

        let state = Box::new(UiState { proxy, address: Cell::new(address) });
        let data = (&*state as *const UiState) as usize;
        let _ = SetWindowSubclass(parent, Some(parent_subclass), PARENT_SUBCLASS, data);
        let _ = SetWindowSubclass(address, Some(edit_subclass), EDIT_SUBCLASS, data);

        let ui = Self { parent, background, brand, buttons: [back, forward, home, reload], address, go, font, state };
        ui.resize(PhysicalSize::new(width, 800));
        ui
    }

    pub(crate) fn resize(&self, size: PhysicalSize<u32>) {
        let width = size.width as i32;
        unsafe {
            let _ = MoveWindow(self.background, 0, 0, width, BAR_HEIGHT, true);
            let _ = MoveWindow(self.brand, 14, 11, 34, 36, true);
            for (index, button) in self.buttons.iter().enumerate() {
                let x = 56 + index as i32 * 36;
                let _ = MoveWindow(*button, x, 12, 32, 34, true);
            }
            let go_width = 56;
            let address_x = 208;
            let address_width = (width - address_x - go_width - 22).max(100);
            let _ = MoveWindow(self.address, address_x, 12, address_width, 34, true);
            let _ = MoveWindow(self.go, address_x + address_width + 7, 12, go_width, 34, true);
        }
    }

    pub(crate) fn set_address(&self, value: &str) {
        let wide: Vec<u16> = value.encode_utf16().chain(std::iter::once(0)).collect();
        unsafe { let _ = SetWindowTextW(self.address, PCWSTR(wide.as_ptr())); }
    }

    pub(crate) fn focus_address(&self) {
        unsafe {
            let _ = SetFocus(Some(self.address));
            let _ = SendMessageW(self.address, 0x00B1, Some(WPARAM(0)), Some(LPARAM(-1)));
        }
    }
}

impl Drop for NativeUi {
    fn drop(&mut self) {
        unsafe {
            let _ = RemoveWindowSubclass(self.parent, Some(parent_subclass), PARENT_SUBCLASS);
            let _ = RemoveWindowSubclass(self.address, Some(edit_subclass), EDIT_SUBCLASS);
            let _ = DeleteObject(self.font.into());
            for hwnd in [self.background, self.brand, self.buttons[0], self.buttons[1], self.buttons[2], self.buttons[3], self.address, self.go] {
                let _ = DestroyWindow(hwnd);
            }
        }
        let _ = &self.state;
    }
}

unsafe fn create_child(parent: HWND, instance: HINSTANCE, class: PCWSTR, text: PCWSTR, style: u32, x: i32, y: i32, width: i32, height: i32, id: usize) -> HWND {
    CreateWindowExW(
        Default::default(), class, text, WS_CHILD | WS_VISIBLE | windows::Win32::UI::WindowsAndMessaging::WINDOW_STYLE(style),
        x, y, width, height, Some(parent), Some(windows::Win32::UI::WindowsAndMessaging::HMENU(id as *mut c_void)), Some(instance), None,
    ).expect("Could not create a native X Browser control")
}

unsafe fn create_button(parent: HWND, instance: HINSTANCE, label: PCWSTR, id: usize) -> HWND {
    create_child(parent, instance, w!("BUTTON"), label, 0x50000000 | BS_PUSHBUTTON as u32 | BS_FLAT as u32 | WS_TABSTOP.0, 0, 0, 32, 34, id)
}

unsafe fn read_address(hwnd: HWND) -> String {
    let length = GetWindowTextLengthW(hwnd).max(0) as usize;
    let mut buffer = vec![0u16; length + 1];
    let read = GetWindowTextW(hwnd, &mut buffer);
    String::from_utf16_lossy(&buffer[..read.max(0) as usize])
}

unsafe fn submit(state: &UiState) {
    let value = read_address(state.address.get());
    if !value.trim().is_empty() { let _ = state.proxy.send_event(Action::Navigate(value)); }
}

unsafe extern "system" fn parent_subclass(hwnd: HWND, message: u32, wparam: WPARAM, lparam: LPARAM, _subclass: usize, data: usize) -> LRESULT {
    if message == WM_COMMAND {
        let id = wparam.0 & 0xFFFF;
        let state = &*(data as *const UiState);
        let action = match id {
            ID_BACK => Some(Action::Back),
            ID_FORWARD => Some(Action::Forward),
            ID_HOME => Some(Action::Home),
            ID_RELOAD => Some(Action::Reload),
            ID_GO => { submit(state); None },
            _ => None,
        };
        if let Some(action) = action { let _ = state.proxy.send_event(action); }
    }
    DefSubclassProc(hwnd, message, wparam, lparam)
}

unsafe extern "system" fn edit_subclass(hwnd: HWND, message: u32, wparam: WPARAM, lparam: LPARAM, _subclass: usize, data: usize) -> LRESULT {
    let state = &*(data as *const UiState);
    if message == WM_KEYDOWN && wparam.0 == VK_RETURN { submit(state); return LRESULT(0); }
    if message == WM_KEYDOWN && wparam.0 == VK_L {
        let ctrl = GetKeyState(VK_CONTROL) < 0;
        if ctrl {
            let _ = SendMessageW(hwnd, 0x00B1, Some(WPARAM(0)), Some(LPARAM(-1)));
            return LRESULT(0);
        }
    }
    DefSubclassProc(hwnd, message, wparam, lparam)
}

pub(crate) fn parent_hwnd(window: &winit::window::Window) -> HWND {
    use winit::raw_window_handle::{HasWindowHandle, RawWindowHandle};
    match window.window_handle().expect("Could not get the native window handle").as_raw() {
        RawWindowHandle::Win32(handle) => HWND(handle.hwnd.get() as *mut c_void),
        _ => panic!("X Browser native controls require a Windows window"),
    }
}
