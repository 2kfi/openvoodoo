use std::ffi::{CStr, CString};
use std::marker::PhantomData;
use std::os::raw::{c_char, c_int};
use std::ptr;

#[repr(C)]
pub struct OVSurface {
    _private: [u8; 0],
}
#[repr(C)]
pub struct OVRasterizer {
    _private: [u8; 0],
}
#[repr(C)]
pub struct OVConfig {
    _private: [u8; 0],
}

pub const OV_FORMAT_PAL8: c_int = 0;
pub const OV_FORMAT_L8: c_int = 1;
pub const OV_FORMAT_RGB555: c_int = 2;
pub const OV_FORMAT_RGB565: c_int = 3;
pub const OV_FORMAT_RGB888: c_int = 4;
pub const OV_FORMAT_ARGB8888: c_int = 5;
pub const OV_TRANSFORM_VIEW: c_int = 0;
pub const OV_TRANSFORM_PROJECTION: c_int = 1;
pub const OV_TRANSFORM_WORLD: c_int = 2;
pub const OV_BLEND_NONE: c_int = 0;
pub const OV_BLEND_ALPHA: c_int = 1;
pub const OV_BLEND_ADDITIVE: c_int = 2;
pub const OV_BLEND_MULTIPLY: c_int = 3;

unsafe extern "C" {
    fn ov_version() -> *const c_char;
    fn ov_surface_create(width: c_int, height: c_int, format: c_int) -> *mut OVSurface;
    fn ov_surface_destroy(surface: *mut OVSurface);
    fn ov_surface_width(surface: *const OVSurface) -> c_int;
    fn ov_surface_height(surface: *const OVSurface) -> c_int;
    fn ov_surface_format(surface: *const OVSurface) -> c_int;
    fn ov_surface_clear(surface: *mut OVSurface, argb: u32);
    fn ov_surface_pixel(surface: *const OVSurface, x: c_int, y: c_int) -> u32;
    fn ov_surface_set(surface: *mut OVSurface, x: c_int, y: c_int, argb: u32);
    fn ov_surface_blit(
        dst: *mut OVSurface,
        src: *const OVSurface,
        sx: c_int,
        sy: c_int,
        sw: c_int,
        sh: c_int,
        dx: c_int,
        dy: c_int,
        dw: c_int,
        dh: c_int,
        flags: c_int,
    ) -> c_int;
    fn ov_rasterizer_create(target: *mut OVSurface) -> *mut OVRasterizer;
    fn ov_rasterizer_destroy(rasterizer: *mut OVRasterizer);
    fn ov_rasterizer_set_viewport(r: *mut OVRasterizer, x: c_int, y: c_int, w: c_int, h: c_int);
    fn ov_rasterizer_set_transform(r: *mut OVRasterizer, state: c_int, matrix16: *const f32);
    fn ov_rasterizer_set_texture(r: *mut OVRasterizer, texture: *const OVSurface);
    fn ov_rasterizer_set_blend(r: *mut OVRasterizer, mode: c_int);
    fn ov_rasterizer_set_depth_test(r: *mut OVRasterizer, enabled: c_int);
    fn ov_rasterizer_set_fog(r: *mut OVRasterizer, enabled: c_int, argb: u32, start: f32, end: f32);
    fn ov_rasterizer_clear(r: *mut OVRasterizer, argb: u32, depth: f32);
    fn ov_rasterizer_draw_triangles(r: *mut OVRasterizer, vertices: *const f32, count: c_int);
    fn ov_rasterizer_draw_lines(r: *mut OVRasterizer, vertices: *const f32, count: c_int);
    fn ov_config_new() -> *mut OVConfig;
    fn ov_config_load(path: *const c_char) -> *mut OVConfig;
    fn ov_config_free(config: *mut OVConfig);
    fn ov_config_clear(config: *mut OVConfig);
    fn ov_config_has(config: *const OVConfig, key: *const c_char) -> c_int;
    fn ov_config_get_int(config: *const OVConfig, key: *const c_char, fallback: c_int) -> c_int;
    fn ov_config_get_bool(config: *const OVConfig, key: *const c_char, fallback: c_int) -> c_int;
    fn ov_config_get_string(
        config: *const OVConfig,
        key: *const c_char,
        fallback: *const c_char,
    ) -> *const c_char;
    fn ov_config_set_int(config: *mut OVConfig, key: *const c_char, value: c_int);
    fn ov_config_set_bool(config: *mut OVConfig, key: *const c_char, value: c_int);
    fn ov_config_set_string(config: *mut OVConfig, key: *const c_char, value: *const c_char);
    fn ov_config_save(config: *const OVConfig, path: *const c_char) -> c_int;
}

fn c_string(value: &str) -> CString {
    CString::new(value).expect("string contains a NUL byte")
}

pub fn version() -> String {
    unsafe { CStr::from_ptr(ov_version()) }
        .to_string_lossy()
        .into_owned()
}

pub struct Surface {
    ptr: *mut OVSurface,
}

impl Surface {
    pub fn new(width: c_int, height: c_int, format: c_int) -> Option<Self> {
        let ptr = unsafe { ov_surface_create(width, height, format) };
        (!ptr.is_null()).then_some(Self { ptr })
    }

    pub fn as_ptr(&self) -> *mut OVSurface {
        self.ptr
    }

    pub fn width(&self) -> c_int {
        unsafe { ov_surface_width(self.ptr) }
    }

    pub fn height(&self) -> c_int {
        unsafe { ov_surface_height(self.ptr) }
    }

    pub fn format(&self) -> c_int {
        unsafe { ov_surface_format(self.ptr) }
    }

    pub fn clear(&mut self, argb: u32) {
        unsafe { ov_surface_clear(self.ptr, argb) }
    }

    pub fn pixel(&self, x: c_int, y: c_int) -> u32 {
        unsafe { ov_surface_pixel(self.ptr, x, y) }
    }

    pub fn set(&mut self, x: c_int, y: c_int, argb: u32) {
        unsafe { ov_surface_set(self.ptr, x, y, argb) }
    }

    #[allow(clippy::too_many_arguments)]
    pub fn blit(
        &mut self,
        src: &Surface,
        sx: c_int,
        sy: c_int,
        sw: c_int,
        sh: c_int,
        dx: c_int,
        dy: c_int,
        dw: c_int,
        dh: c_int,
        flags: c_int,
    ) -> bool {
        unsafe { ov_surface_blit(self.ptr, src.ptr, sx, sy, sw, sh, dx, dy, dw, dh, flags) != 0 }
    }
}

impl Drop for Surface {
    fn drop(&mut self) {
        unsafe { ov_surface_destroy(self.ptr) }
    }
}

pub struct Rasterizer<'a> {
    ptr: *mut OVRasterizer,
    _target: PhantomData<&'a mut Surface>,
}

impl<'a> Rasterizer<'a> {
    pub fn new(target: &'a mut Surface) -> Self {
        let ptr = unsafe { ov_rasterizer_create(target.as_ptr()) };
        assert!(!ptr.is_null(), "failed to create rasterizer");
        Self {
            ptr,
            _target: PhantomData,
        }
    }

    pub fn set_viewport(&mut self, x: c_int, y: c_int, w: c_int, h: c_int) {
        unsafe { ov_rasterizer_set_viewport(self.ptr, x, y, w, h) }
    }

    pub fn set_transform(&mut self, state: c_int, matrix16: &[f32; 16]) {
        unsafe { ov_rasterizer_set_transform(self.ptr, state, matrix16.as_ptr()) }
    }

    pub fn set_texture(&mut self, texture: Option<&Surface>) {
        let ptr = texture.map_or(ptr::null(), |s| s.as_ptr() as *const OVSurface);
        unsafe { ov_rasterizer_set_texture(self.ptr, ptr) }
    }

    pub fn set_blend(&mut self, mode: c_int) {
        unsafe { ov_rasterizer_set_blend(self.ptr, mode) }
    }

    pub fn set_depth_test(&mut self, enabled: bool) {
        unsafe { ov_rasterizer_set_depth_test(self.ptr, enabled as c_int) }
    }

    pub fn set_fog(&mut self, enabled: bool, argb: u32, start: f32, end: f32) {
        unsafe { ov_rasterizer_set_fog(self.ptr, enabled as c_int, argb, start, end) }
    }

    pub fn clear(&mut self, argb: u32, depth: f32) {
        unsafe { ov_rasterizer_clear(self.ptr, argb, depth) }
    }

    pub fn draw_triangles(&mut self, vertices: &[f32]) {
        assert_eq!(vertices.len() % 10, 0, "vertices are 10 floats each");
        unsafe {
            ov_rasterizer_draw_triangles(
                self.ptr,
                vertices.as_ptr(),
                (vertices.len() / 10) as c_int,
            )
        }
    }

    pub fn draw_lines(&mut self, vertices: &[f32]) {
        assert_eq!(vertices.len() % 10, 0, "vertices are 10 floats each");
        unsafe {
            ov_rasterizer_draw_lines(self.ptr, vertices.as_ptr(), (vertices.len() / 10) as c_int)
        }
    }
}

impl Drop for Rasterizer<'_> {
    fn drop(&mut self) {
        unsafe { ov_rasterizer_destroy(self.ptr) }
    }
}

pub struct Config {
    ptr: *mut OVConfig,
}

impl Config {
    pub fn new() -> Self {
        let ptr = unsafe { ov_config_new() };
        assert!(!ptr.is_null(), "failed to create config");
        Self { ptr }
    }

    pub fn load(path: &str) -> Option<Self> {
        let path = c_string(path);
        let ptr = unsafe { ov_config_load(path.as_ptr()) };
        (!ptr.is_null()).then_some(Self { ptr })
    }

    pub fn clear(&mut self) {
        unsafe { ov_config_clear(self.ptr) }
    }

    pub fn has(&self, key: &str) -> bool {
        let key = c_string(key);
        unsafe { ov_config_has(self.ptr, key.as_ptr()) != 0 }
    }

    pub fn get_int(&self, key: &str, fallback: c_int) -> c_int {
        let key = c_string(key);
        unsafe { ov_config_get_int(self.ptr, key.as_ptr(), fallback) }
    }

    pub fn get_bool(&self, key: &str, fallback: bool) -> bool {
        let key = c_string(key);
        unsafe { ov_config_get_bool(self.ptr, key.as_ptr(), fallback as c_int) != 0 }
    }

    pub fn get_string(&self, key: &str, fallback: &str) -> String {
        let key = c_string(key);
        let fallback = c_string(fallback);
        // C returns a thread-local buffer; copy before making another FFI call.
        unsafe {
            CStr::from_ptr(ov_config_get_string(
                self.ptr,
                key.as_ptr(),
                fallback.as_ptr(),
            ))
            .to_string_lossy()
            .into_owned()
        }
    }

    pub fn set_int(&mut self, key: &str, value: c_int) {
        let key = c_string(key);
        unsafe { ov_config_set_int(self.ptr, key.as_ptr(), value) }
    }

    pub fn set_bool(&mut self, key: &str, value: bool) {
        let key = c_string(key);
        unsafe { ov_config_set_bool(self.ptr, key.as_ptr(), value as c_int) }
    }

    pub fn set_string(&mut self, key: &str, value: &str) {
        let key = c_string(key);
        let value = c_string(value);
        unsafe { ov_config_set_string(self.ptr, key.as_ptr(), value.as_ptr()) }
    }

    pub fn save(&self, path: &str) -> bool {
        let path = c_string(path);
        unsafe { ov_config_save(self.ptr, path.as_ptr()) != 0 }
    }
}

impl Default for Config {
    fn default() -> Self {
        Self::new()
    }
}

impl Drop for Config {
    fn drop(&mut self) {
        unsafe { ov_config_free(self.ptr) }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::fs;
    use std::time::{SystemTime, UNIX_EPOCH};

    // The C ABI decodes the packed ARGB bits from float slot 7 of each vertex.
    fn vertex(x: f32, y: f32, z: f32, argb: u32, u: f32, v: f32) -> [f32; 10] {
        [x, y, z, 1.0, 0.0, 0.0, 1.0, f32::from_bits(argb), u, v]
    }

    fn pixel(surface: *const OVSurface, x: c_int, y: c_int) -> u32 {
        unsafe { ov_surface_pixel(surface, x, y) }
    }

    #[test]
    fn surface_clear_and_pixel() {
        let mut surface = Surface::new(4, 4, OV_FORMAT_ARGB8888).expect("surface creation failed");
        assert_eq!((surface.width(), surface.height()), (4, 4));
        surface.clear(0xffff0000);
        assert_eq!(surface.pixel(2, 2), 0xffff0000);
        surface.set(2, 2, 0xff00ff00);
        assert_eq!(surface.pixel(2, 2), 0xff00ff00);
    }

    #[test]
    fn rasterizer_clear_and_pixel_via_surface() {
        let mut surface = Surface::new(4, 4, OV_FORMAT_ARGB8888).expect("surface creation failed");
        let mut rasterizer = Rasterizer::new(&mut surface);
        rasterizer.set_viewport(0, 0, 4, 4);
        rasterizer.clear(0xff0000ff, 1.0);
        drop(rasterizer);
        assert_eq!(surface.pixel(3, 3), 0xff0000ff);
    }

    #[test]
    fn surface_as_ptr_is_stable() {
        let surface = Surface::new(2, 2, OV_FORMAT_ARGB8888).expect("surface creation failed");
        let other = Surface::new(2, 2, OV_FORMAT_ARGB8888).expect("surface creation failed");
        let ptr = surface.as_ptr();
        assert!(!ptr.is_null());
        assert_eq!(ptr, surface.as_ptr());
        assert_ne!(ptr, other.as_ptr());
    }

    #[test]
    fn surface_blit_copies_and_rejects_size_mismatch() {
        let mut src = Surface::new(2, 2, OV_FORMAT_ARGB8888).expect("surface creation failed");
        src.clear(0xffff0000);
        let mut dst = Surface::new(4, 4, OV_FORMAT_ARGB8888).expect("surface creation failed");
        dst.clear(0xff000000);

        assert!(dst.blit(&src, 0, 0, 2, 2, 1, 1, 2, 2, 0));
        assert_eq!(dst.pixel(1, 1), 0xffff0000);
        assert_eq!(dst.pixel(0, 0), 0xff000000);
        assert!(!dst.blit(&src, 0, 0, 2, 2, 0, 0, 3, 3, 0));
    }

    #[test]
    fn rasterizer_set_transform_affects_draw() {
        let mut surface =
            Surface::new(64, 64, OV_FORMAT_ARGB8888).expect("surface creation failed");
        let target = surface.as_ptr();
        let mut rasterizer = Rasterizer::new(&mut surface);
        let triangle = [
            vertex(-1.0, -1.0, 0.0, 0xffff0000, 0.0, 0.0),
            vertex(1.0, -1.0, 0.0, 0xffff0000, 1.0, 0.0),
            vertex(0.0, 1.0, 0.0, 0xffff0000, 0.5, 1.0),
        ]
        .concat();

        let mut shifted = [0.0f32; 16];
        shifted[0] = 1.0;
        shifted[5] = 1.0;
        shifted[10] = 1.0;
        shifted[12] = 2.0;
        shifted[15] = 1.0;
        rasterizer.set_transform(OV_TRANSFORM_WORLD, &shifted);
        rasterizer.clear(0xff000000, 1.0);
        rasterizer.draw_triangles(&triangle);
        assert_eq!(pixel(target, 32, 32), 0xff000000);

        let identity = [
            1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 1.0,
        ];
        rasterizer.set_transform(OV_TRANSFORM_WORLD, &identity);
        rasterizer.clear(0xff000000, 1.0);
        rasterizer.draw_triangles(&triangle);
        assert_eq!(pixel(target, 32, 32), 0xffff0000);
    }

    #[test]
    fn rasterizer_set_texture_toggles_sampling() {
        let mut surface =
            Surface::new(64, 64, OV_FORMAT_ARGB8888).expect("surface creation failed");
        let mut texture = Surface::new(2, 2, OV_FORMAT_ARGB8888).expect("texture creation failed");
        texture.clear(0xff0000ff);
        let target = surface.as_ptr();
        let mut rasterizer = Rasterizer::new(&mut surface);
        rasterizer.set_depth_test(false);
        let triangle = [
            vertex(-1.0, -1.0, 0.0, 0xffffffff, 0.0, 0.0),
            vertex(1.0, -1.0, 0.0, 0xffffffff, 1.0, 0.0),
            vertex(0.0, 1.0, 0.0, 0xffffffff, 0.5, 1.0),
        ]
        .concat();

        rasterizer.clear(0xff000000, 1.0);
        rasterizer.set_texture(Some(&texture));
        rasterizer.draw_triangles(&triangle);
        assert_eq!(pixel(target, 32, 32), 0xff0000ff);

        rasterizer.clear(0xff000000, 1.0);
        rasterizer.set_texture(None);
        rasterizer.draw_triangles(&triangle);
        assert_eq!(pixel(target, 32, 32), 0xffffffff);
    }

    #[test]
    fn rasterizer_set_blend_modes_are_observable() {
        let mut surface =
            Surface::new(64, 64, OV_FORMAT_ARGB8888).expect("surface creation failed");
        let target = surface.as_ptr();
        let mut rasterizer = Rasterizer::new(&mut surface);
        rasterizer.set_depth_test(false);
        let opaque = [
            vertex(-1.0, -1.0, 0.0, 0xffff0000, 0.0, 0.0),
            vertex(1.0, -1.0, 0.0, 0xffff0000, 1.0, 0.0),
            vertex(0.0, 1.0, 0.0, 0xffff0000, 0.5, 1.0),
        ]
        .concat();
        let translucent = [
            vertex(-1.0, -1.0, 0.0, 0x80ff0000, 0.0, 0.0),
            vertex(1.0, -1.0, 0.0, 0x80ff0000, 1.0, 0.0),
            vertex(0.0, 1.0, 0.0, 0x80ff0000, 0.5, 1.0),
        ]
        .concat();

        rasterizer.clear(0xff000000, 1.0);
        rasterizer.set_blend(OV_BLEND_NONE);
        rasterizer.draw_triangles(&opaque);
        assert_eq!(pixel(target, 32, 32), 0xffff0000);

        rasterizer.clear(0xff000000, 1.0);
        rasterizer.set_blend(OV_BLEND_ALPHA);
        rasterizer.draw_triangles(&translucent);
        assert_eq!(pixel(target, 32, 32), 0xff800000);

        rasterizer.clear(0xff0000ff, 1.0);
        rasterizer.set_blend(OV_BLEND_ADDITIVE);
        rasterizer.draw_triangles(&opaque);
        assert_eq!(pixel(target, 32, 32), 0xffff00ff);
    }

    #[test]
    fn rasterizer_set_depth_test_controls_overwrites() {
        let mut surface =
            Surface::new(64, 64, OV_FORMAT_ARGB8888).expect("surface creation failed");
        let target = surface.as_ptr();
        let mut rasterizer = Rasterizer::new(&mut surface);
        let near = [
            vertex(-1.0, -1.0, -0.5, 0xffff0000, 0.0, 0.0),
            vertex(1.0, -1.0, -0.5, 0xffff0000, 1.0, 0.0),
            vertex(0.0, 1.0, -0.5, 0xffff0000, 0.5, 1.0),
        ]
        .concat();
        let far = [
            vertex(-1.0, -1.0, 0.5, 0xff0000ff, 0.0, 0.0),
            vertex(1.0, -1.0, 0.5, 0xff0000ff, 1.0, 0.0),
            vertex(0.0, 1.0, 0.5, 0xff0000ff, 0.5, 1.0),
        ]
        .concat();

        rasterizer.set_depth_test(false);
        rasterizer.clear(0xff000000, 1.0);
        rasterizer.draw_triangles(&near);
        rasterizer.draw_triangles(&far);
        assert_eq!(pixel(target, 32, 32), 0xff0000ff);

        rasterizer.set_depth_test(true);
        rasterizer.clear(0xff000000, 1.0);
        rasterizer.draw_triangles(&near);
        rasterizer.draw_triangles(&far);
        assert_eq!(pixel(target, 32, 32), 0xffff0000);
    }

    #[test]
    fn rasterizer_set_fog_toggles_color_blend() {
        let mut surface =
            Surface::new(64, 64, OV_FORMAT_ARGB8888).expect("surface creation failed");
        let target = surface.as_ptr();
        let mut rasterizer = Rasterizer::new(&mut surface);
        let triangle = [
            vertex(-1.0, -1.0, 0.8, 0xffff0000, 0.0, 0.0),
            vertex(1.0, -1.0, 0.8, 0xffff0000, 1.0, 0.0),
            vertex(0.0, 1.0, 0.8, 0xffff0000, 0.5, 1.0),
        ]
        .concat();

        rasterizer.set_fog(true, 0xff00ff00, 0.4, 0.6);
        rasterizer.clear(0xff000000, 1.0);
        rasterizer.draw_triangles(&triangle);
        assert_eq!(pixel(target, 32, 32), 0xff00ff00);

        rasterizer.set_fog(false, 0xff00ff00, 0.4, 0.6);
        rasterizer.clear(0xff000000, 1.0);
        rasterizer.draw_triangles(&triangle);
        assert_eq!(pixel(target, 32, 32), 0xffff0000);
    }

    #[test]
    fn rasterizer_draw_triangles_paints_inside_triangle() {
        let mut surface =
            Surface::new(32, 32, OV_FORMAT_ARGB8888).expect("surface creation failed");
        let target = surface.as_ptr();
        let mut rasterizer = Rasterizer::new(&mut surface);
        let triangle = [
            vertex(-1.0, -1.0, 0.0, 0xffff0000, 0.0, 0.0),
            vertex(1.0, -1.0, 0.0, 0xffff0000, 1.0, 0.0),
            vertex(0.0, 1.0, 0.0, 0xffff0000, 0.5, 1.0),
        ]
        .concat();

        rasterizer.clear(0xff000000, 1.0);
        rasterizer.draw_triangles(&triangle);
        assert_eq!(pixel(target, 16, 16), 0xffff0000);
        assert_eq!(pixel(target, 1, 1), 0xff000000);
    }

    #[test]
    #[should_panic(expected = "vertices are 10 floats each")]
    fn rasterizer_draw_triangles_rejects_bad_vertex_length() {
        let mut surface = Surface::new(2, 2, OV_FORMAT_ARGB8888).expect("surface creation failed");
        let mut rasterizer = Rasterizer::new(&mut surface);
        rasterizer.draw_triangles(&[0.0; 11]);
    }

    #[test]
    fn rasterizer_draw_lines_paints_line() {
        let mut surface =
            Surface::new(64, 64, OV_FORMAT_ARGB8888).expect("surface creation failed");
        let target = surface.as_ptr();
        let mut rasterizer = Rasterizer::new(&mut surface);
        let line = [
            vertex(-1.0, 0.0, 0.0, 0xffff0000, 0.0, 0.0),
            vertex(1.0, 0.0, 0.0, 0xffff0000, 1.0, 0.0),
        ]
        .concat();

        rasterizer.clear(0xff000000, 1.0);
        rasterizer.draw_lines(&line);
        assert_eq!(pixel(target, 32, 32), 0xffff0000);
        assert_eq!(pixel(target, 32, 2), 0xff000000);
    }

    #[test]
    #[should_panic(expected = "vertices are 10 floats each")]
    fn rasterizer_draw_lines_rejects_bad_vertex_length() {
        let mut surface = Surface::new(2, 2, OV_FORMAT_ARGB8888).expect("surface creation failed");
        let mut rasterizer = Rasterizer::new(&mut surface);
        rasterizer.draw_lines(&[0.0; 11]);
    }

    #[test]
    fn config_save_and_load() {
        let stamp = SystemTime::now()
            .duration_since(UNIX_EPOCH)
            .unwrap()
            .as_nanos();
        let dir = std::env::temp_dir();
        let initial = dir.join(format!(
            "ov_rust_initial_{}_{}.ini",
            std::process::id(),
            stamp
        ));
        let saved = dir.join(format!(
            "ov_rust_saved_{}_{}.ini",
            std::process::id(),
            stamp
        ));
        fs::write(&initial, "seed=1\n").unwrap();

        let mut config = Config::load(initial.to_str().unwrap()).expect("config load failed");
        assert_eq!(config.get_int("seed", 0), 1);
        config.set_int("quality", 7);
        config.set_bool("enabled", true);
        config.set_string("name", "rust");
        let name = config.get_string("name", "none");
        config.set_string("name", "changed");
        assert_eq!(name, "rust");
        assert!(config.save(saved.to_str().unwrap()));

        let loaded = Config::load(saved.to_str().unwrap()).expect("saved config load failed");
        assert_eq!(loaded.get_int("quality", 0), 7);
        assert!(loaded.get_bool("enabled", false));
        assert_eq!(loaded.get_string("name", "none"), "changed");

        drop(loaded);
        drop(config);
        let _ = fs::remove_file(&initial);
        let _ = fs::remove_file(&saved);
    }

    #[test]
    fn version_is_non_empty() {
        assert!(!version().is_empty());
    }
}
