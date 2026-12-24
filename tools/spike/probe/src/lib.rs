//! SPIKE (THROWAWAY): U9 capability probe. Synthetic data only.
//!
//! Logs GL driver identity, limits and extensions, runs conformance-style
//! checks for every feature the renderer spike uses, probes which thermal and
//! clock sensors are readable, and prints a verdict line:
//!   U9_VERDICT=CONTINUE | CONTINUE_WITH_FALLBACKS | STOP
//!
//! NOTE: unsafe is used here for GL calls only (glow's API is unsafe). This
//! crate is spike tooling and is treated as render-crate-equivalent; flagged
//! to the Manager as a deviation from the unsafe policy.
//! NOTE: written against glow 0.16 / glutin 0.32 / winit 0.30 and not yet
//! compiled. CI is the first real build.

use std::{
    fmt::Write as _,
    fs,
    path::{Path, PathBuf},
    time::{Duration, Instant},
};

use glow::HasContext;
use glutin::{
    config::ConfigTemplateBuilder,
    context::{ContextApi, ContextAttributesBuilder, GlProfile, NotCurrentGlContext, Version},
    display::GetGlDisplay,
    prelude::*,
};
use glutin_winit::{DisplayBuilder, GlWindow};
use raw_window_handle::HasWindowHandle;
use winit::{
    application::ApplicationHandler,
    event::WindowEvent,
    event_loop::{ActiveEventLoop, EventLoop},
    window::{Window, WindowId},
};

// ---------------------------------------------------------------- logging

#[cfg(target_os = "android")]
fn log_line(s: &str) {
    use std::ffi::CString;
    use std::os::raw::c_char;
    #[link(name = "log")]
    extern "C" {
        fn __android_log_write(prio: i32, tag: *const c_char, text: *const c_char) -> i32;
    }
    let tag = CString::new("u9_probe").unwrap();
    if let Ok(text) = CString::new(s.replace('\0', "")) {
        // SAFETY: both pointers are valid NUL-terminated strings for the call.
        unsafe {
            __android_log_write(4, tag.as_ptr(), text.as_ptr());
        }
    }
}

#[cfg(not(target_os = "android"))]
fn log_line(s: &str) {
    println!("{s}");
}

// ----------------------------------------------------------------- report

#[derive(Default)]
struct Report {
    text: String,
    fails: Vec<&'static str>,
}

impl Report {
    fn line(&mut self, s: impl AsRef<str>) {
        log_line(s.as_ref());
        self.text.push_str(s.as_ref());
        self.text.push('\n');
    }

    fn check(&mut self, id: &'static str, ok: bool, detail: impl AsRef<str>) {
        let tag = if ok { "PASS" } else { "FAIL" };
        self.line(format!("[{tag}] {id}: {}", detail.as_ref()));
        if !ok {
            self.fails.push(id);
        }
    }

    fn failed(&self, id: &str) -> bool {
        self.fails.iter().any(|f| *f == id)
    }

    fn verdict(&self) -> &'static str {
        let depth_both_failed = self.failed("C4_fbo_depth24") && self.failed("C4_fbo_depth16");
        if self.failed("C1_es3_context") || self.failed("C3_combiner_shader") || depth_both_failed {
            "STOP"
        } else if self.fails.is_empty() {
            "CONTINUE"
        } else {
            "CONTINUE_WITH_FALLBACKS"
        }
    }
}

// ------------------------------------------------------------- GL helpers

unsafe fn compile(gl: &glow::Context, kind: u32, src: &str) -> Result<glow::Shader, String> {
    let s = gl.create_shader(kind)?;
    gl.shader_source(s, src);
    gl.compile_shader(s);
    if gl.get_shader_compile_status(s) {
        Ok(s)
    } else {
        let log = gl.get_shader_info_log(s);
        gl.delete_shader(s);
        Err(log)
    }
}

/// Builds an offscreen RGBA8 + depth framebuffer, clears it red, reads a pixel back.
/// Returns (complete, readback_ok).
unsafe fn fbo_test(gl: &glow::Context, depth_format: u32) -> (bool, bool) {
    let tex = gl.create_texture().unwrap();
    gl.bind_texture(glow::TEXTURE_2D, Some(tex));
    gl.tex_image_2d(
        glow::TEXTURE_2D,
        0,
        glow::RGBA8 as i32,
        400,
        240,
        0,
        glow::RGBA,
        glow::UNSIGNED_BYTE,
        glow::PixelUnpackData::Slice(None),
    );
    let rb = gl.create_renderbuffer().unwrap();
    gl.bind_renderbuffer(glow::RENDERBUFFER, Some(rb));
    gl.renderbuffer_storage(glow::RENDERBUFFER, depth_format, 400, 240);
    let fbo = gl.create_framebuffer().unwrap();
    gl.bind_framebuffer(glow::FRAMEBUFFER, Some(fbo));
    gl.framebuffer_texture_2d(
        glow::FRAMEBUFFER,
        glow::COLOR_ATTACHMENT0,
        glow::TEXTURE_2D,
        Some(tex),
        0,
    );
    gl.framebuffer_renderbuffer(
        glow::FRAMEBUFFER,
        glow::DEPTH_ATTACHMENT,
        glow::RENDERBUFFER,
        Some(rb),
    );
    let complete = gl.check_framebuffer_status(glow::FRAMEBUFFER) == glow::FRAMEBUFFER_COMPLETE;
    let mut readback_ok = false;
    if complete {
        gl.clear_color(1.0, 0.0, 0.0, 1.0);
        gl.clear(glow::COLOR_BUFFER_BIT | glow::DEPTH_BUFFER_BIT);
        let mut px = [0u8; 4];
        gl.read_pixels(
            10,
            10,
            1,
            1,
            glow::RGBA,
            glow::UNSIGNED_BYTE,
            glow::PixelPackData::Slice(Some(&mut px)),
        );
        readback_ok = px == [255, 0, 0, 255];
    }
    gl.bind_framebuffer(glow::FRAMEBUFFER, None);
    gl.delete_framebuffer(fbo);
    gl.delete_renderbuffer(rb);
    gl.delete_texture(tex);
    (complete, readback_ok)
}

/// Multisampled renderbuffer framebuffer completeness test.
unsafe fn msaa_test(gl: &glow::Context, samples: i32) -> bool {
    let color = gl.create_renderbuffer().unwrap();
    gl.bind_renderbuffer(glow::RENDERBUFFER, Some(color));
    gl.renderbuffer_storage_multisample(glow::RENDERBUFFER, samples, glow::RGBA8, 400, 240);
    let depth = gl.create_renderbuffer().unwrap();
    gl.bind_renderbuffer(glow::RENDERBUFFER, Some(depth));
    gl.renderbuffer_storage_multisample(
        glow::RENDERBUFFER,
        samples,
        glow::DEPTH_COMPONENT24,
        400,
        240,
    );
    let fbo = gl.create_framebuffer().unwrap();
    gl.bind_framebuffer(glow::FRAMEBUFFER, Some(fbo));
    gl.framebuffer_renderbuffer(
        glow::FRAMEBUFFER,
        glow::COLOR_ATTACHMENT0,
        glow::RENDERBUFFER,
        Some(color),
    );
    gl.framebuffer_renderbuffer(
        glow::FRAMEBUFFER,
        glow::DEPTH_ATTACHMENT,
        glow::RENDERBUFFER,
        Some(depth),
    );
    let ok = gl.check_framebuffer_status(glow::FRAMEBUFFER) == glow::FRAMEBUFFER_COMPLETE;
    gl.bind_framebuffer(glow::FRAMEBUFFER, None);
    gl.delete_framebuffer(fbo);
    gl.delete_renderbuffer(color);
    gl.delete_renderbuffer(depth);
    ok
}

/// Runs a GPU timer query around a clear. Returns elapsed nanoseconds if it worked.
unsafe fn timer_test(gl: &glow::Context) -> Option<u32> {
    const TIME_ELAPSED: u32 = 0x88BF;
    let q = gl.create_query().ok()?;
    gl.begin_query(TIME_ELAPSED, q);
    gl.clear_color(0.0, 0.0, 0.0, 1.0);
    gl.clear(glow::COLOR_BUFFER_BIT);
    gl.end_query(TIME_ELAPSED);
    let start = Instant::now();
    while gl.get_query_parameter_u32(q, glow::QUERY_RESULT_AVAILABLE) == 0 {
        if start.elapsed() > Duration::from_millis(200) {
            gl.delete_query(q);
            return None;
        }
    }
    let ns = gl.get_query_parameter_u32(q, glow::QUERY_RESULT);
    gl.delete_query(q);
    if gl.get_error() == glow::NO_ERROR {
        Some(ns)
    } else {
        None
    }
}

// ---------------------------------------------------------------- sensors

fn read_trimmed(path: &Path) -> Result<String, String> {
    fs::read_to_string(path)
        .map(|s| s.trim().to_string())
        .map_err(|e| e.to_string())
}

/// Reports which thermal and clock sensors an unrooted app can read.
/// Returns (temperature_readable, gpu_clock_readable).
fn probe_sensors(r: &mut Report) -> (bool, bool) {
    r.line("== SENSORS ==");
    let mut temp_ok = false;
    let mut clock_ok = false;

    if let Ok(dir) = fs::read_dir("/sys/class/thermal") {
        let mut zones: Vec<PathBuf> = dir
            .flatten()
            .map(|e| e.path())
            .filter(|p| {
                p.file_name()
                    .map(|n| n.to_string_lossy().starts_with("thermal_zone"))
                    .unwrap_or(false)
            })
            .collect();
        zones.sort();
        for z in zones.iter().take(40) {
            let kind = read_trimmed(&z.join("type")).unwrap_or_else(|e| format!("(type unreadable: {e})"));
            match read_trimmed(&z.join("temp")) {
                Ok(v) => {
                    temp_ok = true;
                    r.line(format!("[READABLE] {} type={kind} temp={v}", z.display()));
                }
                Err(e) => r.line(format!("[DENIED] {} type={kind}: {e}", z.display())),
            }
        }
    } else {
        r.line("[DENIED] /sys/class/thermal: cannot list");
    }

    let battery = Path::new("/sys/class/power_supply/battery/temp");
    match read_trimmed(battery) {
        Ok(v) => {
            temp_ok = true;
            r.line(format!("[READABLE] {} = {v}", battery.display()));
        }
        Err(e) => r.line(format!("[DENIED] {}: {e}", battery.display())),
    }

    let clock_candidates = [
        "/sys/class/kgsl/kgsl-3d0/gpuclk",
        "/sys/kernel/gpu/gpu_clock",
        "/sys/class/misc/mali0/device/clock",
        "/sys/class/misc/mali0/device/devfreq/cur_freq",
    ];
    for c in clock_candidates {
        match read_trimmed(Path::new(c)) {
            Ok(v) => {
                clock_ok = true;
                r.line(format!("[READABLE] {c} = {v}"));
            }
            Err(e) => r.line(format!("[DENIED] {c}: {e}")),
        }
    }

    // devfreq nodes: list names and current frequency where readable.
    if let Ok(dir) = fs::read_dir("/sys/class/devfreq") {
        for e in dir.flatten() {
            let p = e.path();
            match read_trimmed(&p.join("cur_freq")) {
                Ok(v) => {
                    r.line(format!("[READABLE] {} cur_freq={v}", p.display()));
                    let name = p.file_name().map(|n| n.to_string_lossy().to_lowercase()).unwrap_or_default();
                    if name.contains("gpu") || name.contains("mali") || name.contains("kgsl") {
                        clock_ok = true;
                    }
                }
                Err(e) => r.line(format!("[DENIED] {} cur_freq: {e}", p.display())),
            }
        }
    } else {
        r.line("[DENIED] /sys/class/devfreq: cannot list");
    }

    r.line(format!("SENSOR_TEMPERATURE_READABLE={temp_ok}"));
    r.line(format!("SENSOR_GPU_CLOCK_READABLE={clock_ok}"));
    (temp_ok, clock_ok)
}

// ------------------------------------------------------------------ probe

/// SAFETY: caller must have a current GL context for `gl` on this thread.
unsafe fn probe(gl: &glow::Context, got_es: bool, r: &mut Report) {
    let version = gl.get_parameter_string(glow::VERSION);

    r.line("== IDENTITY ==");
    r.line(format!("GL_VENDOR={}", gl.get_parameter_string(glow::VENDOR)));
    r.line(format!("GL_RENDERER={}", gl.get_parameter_string(glow::RENDERER)));
    r.line(format!("GL_VERSION={version}"));
    r.line(format!(
        "GLSL_VERSION={}",
        gl.get_parameter_string(glow::SHADING_LANGUAGE_VERSION)
    ));
    r.line(format!("CONTEXT_KIND={}", if got_es { "GL ES 3.0 requested" } else { "desktop GL 3.3 core fallback" }));

    let exts = gl.supported_extensions();
    let mut names: Vec<&String> = exts.iter().collect();
    names.sort();
    r.line(format!("EXTENSION_COUNT={}", names.len()));
    for e in &names {
        r.line(format!("EXT {e}"));
    }

    r.line("== LIMITS ==");
    for (name, p) in [
        ("MAX_TEXTURE_SIZE", glow::MAX_TEXTURE_SIZE),
        ("MAX_TEXTURE_IMAGE_UNITS", glow::MAX_TEXTURE_IMAGE_UNITS),
        ("MAX_FRAGMENT_UNIFORM_VECTORS", glow::MAX_FRAGMENT_UNIFORM_VECTORS),
        ("MAX_VERTEX_UNIFORM_VECTORS", glow::MAX_VERTEX_UNIFORM_VECTORS),
        ("MAX_VARYING_VECTORS", glow::MAX_VARYING_VECTORS),
        ("MAX_COLOR_ATTACHMENTS", glow::MAX_COLOR_ATTACHMENTS),
        ("MAX_UNIFORM_BLOCK_SIZE", glow::MAX_UNIFORM_BLOCK_SIZE),
        ("MAX_SAMPLES", glow::MAX_SAMPLES),
        ("NUM_PROGRAM_BINARY_FORMATS", glow::NUM_PROGRAM_BINARY_FORMATS),
    ] {
        r.line(format!("{name}={}", gl.get_parameter_i32(p)));
    }
    // Clear any error left by unsupported queries on a fallback context.
    while gl.get_error() != glow::NO_ERROR {}

    r.line("== CHECKS ==");

    // C1: ES 3.x context (only meaningful on the device path).
    if got_es {
        r.check("C1_es3_context", version.contains("OpenGL ES 3"), &version);
    } else {
        r.line(format!("[INFO] C1_es3_context: not applicable, desktop fallback in use ({version})"));
    }

    // C2: highp float in the fragment stage (U4).
    match gl.get_shader_precision_format(glow::FRAGMENT_SHADER, glow::HIGH_FLOAT) {
        Some(f) => r.check(
            "C2_fragment_highp",
            f.precision != 0,
            format!("range=[{},{}] precision_bits={}", f.range_min, f.range_max, f.precision),
        ),
        None => r.line("[INFO] C2_fragment_highp: precision query not supported on this context"),
    }
    if let Some(f) = gl.get_shader_precision_format(glow::FRAGMENT_SHADER, glow::MEDIUM_FLOAT) {
        r.line(format!(
            "INFO fragment_mediump range=[{},{}] precision_bits={}",
            f.range_min, f.range_max, f.precision
        ));
    }

    // C3: three-sampler combiner-style shader with a uniform block (U1, U6).
    let (vhead, fhead) = if got_es {
        ("#version 300 es\n", "#version 300 es\nprecision highp float;\n")
    } else {
        ("#version 330 core\n", "#version 330 core\n")
    };
    let vs = format!(
        "{vhead}\
         layout(location=0) in vec3 aPos;\n\
         layout(location=1) in vec2 aUV;\n\
         layout(std140) uniform Mats {{ mat4 mvp; }};\n\
         out vec2 vUV;\n\
         void main() {{ vUV = aUV; gl_Position = mvp * vec4(aPos, 1.0); }}\n"
    );
    let fs = format!(
        "{fhead}\
         in vec2 vUV;\n\
         uniform sampler2D t0;\n\
         uniform sampler2D t1;\n\
         uniform sampler2D t2;\n\
         layout(std140) uniform Comb {{ vec4 constColor; }};\n\
         out vec4 o;\n\
         void main() {{\n\
           vec4 a = texture(t0, vUV);\n\
           vec4 b = texture(t1, vUV);\n\
           vec4 c = texture(t2, vUV);\n\
           o = mix(a * b, c, constColor.a);\n\
         }}\n"
    );
    let mut program: Option<glow::Program> = None;
    match compile(gl, glow::VERTEX_SHADER, &vs) {
        Err(e) => r.check("C3_combiner_shader", false, format!("vertex compile failed: {e}")),
        Ok(v) => match compile(gl, glow::FRAGMENT_SHADER, &fs) {
            Err(e) => r.check("C3_combiner_shader", false, format!("fragment compile failed: {e}")),
            Ok(f) => {
                let p = gl.create_program().unwrap();
                gl.attach_shader(p, v);
                gl.attach_shader(p, f);
                let t0 = Instant::now();
                gl.link_program(p);
                let ms = t0.elapsed().as_secs_f64() * 1000.0;
                if gl.get_program_link_status(p) {
                    r.check("C3_combiner_shader", true, format!("link_ms={ms:.2}"));
                    program = Some(p);
                } else {
                    let log = gl.get_program_info_log(p);
                    r.check("C3_combiner_shader", false, format!("link failed: {log}"));
                }
                gl.delete_shader(f);
            }
        },
    }

    // C4: RGBA8 + depth framebuffers with readback (U5, U7).
    for (id, fmt) in [
        ("C4_fbo_depth24", glow::DEPTH_COMPONENT24),
        ("C4_fbo_depth16", glow::DEPTH_COMPONENT16),
    ] {
        let (complete, readback) = fbo_test(gl, fmt);
        r.check(id, complete && readback, format!("complete={complete} readback={readback}"));
    }

    // C5: lookup textures. ES 3.0 has no 1D textures, so lookup tables are 256x1 2D textures (U2).
    {
        let lut: Vec<u8> = (0..=255u8).collect();
        let tex = gl.create_texture().unwrap();
        gl.bind_texture(glow::TEXTURE_2D, Some(tex));
        gl.pixel_store_i32(glow::UNPACK_ALIGNMENT, 1);
        gl.tex_image_2d(
            glow::TEXTURE_2D,
            0,
            glow::R8 as i32,
            256,
            1,
            0,
            glow::RED,
            glow::UNSIGNED_BYTE,
            glow::PixelUnpackData::Slice(Some(&lut)),
        );
        let err = gl.get_error();
        r.check("C5_lookup_r8_256x1", err == glow::NO_ERROR, format!("glError=0x{err:X}"));
        gl.delete_texture(tex);
    }

    // C6: GPU timer queries (U7; decides whether the A5 GPU time column can be filled).
    {
        let has_ext = exts.contains("GL_EXT_disjoint_timer_query");
        let result = timer_test(gl);
        r.check(
            "C6_timer_query",
            result.is_some(),
            format!("ext_GL_EXT_disjoint_timer_query={has_ext} sample_ns={result:?}"),
        );
    }

    // C7: program binaries (U6, shader cache keyed by GPU string + driver version).
    {
        let formats = gl.get_parameter_i32(glow::NUM_PROGRAM_BINARY_FORMATS);
        let mut detail = format!("formats={formats}");
        let mut ok = formats > 0;
        if ok {
            ok = false;
            if let Some(p) = program {
                if let Some(bin) = gl.get_program_binary(p) {
                    detail.push_str(&format!(" binary_bytes={} format=0x{:X}", bin.buffer.len(), bin.format));
                    let p2 = gl.create_program().unwrap();
                    gl.program_binary(p2, &bin);
                    ok = gl.get_program_link_status(p2);
                    detail.push_str(&format!(" reload_ok={ok}"));
                    gl.delete_program(p2);
                } else {
                    detail.push_str(" get_program_binary returned None");
                }
            } else {
                detail.push_str(" (no linked program to test)");
            }
        }
        r.check("C7_program_binary", ok, detail);
    }

    // C8: MSAA renderbuffers.
    {
        let max = gl.get_parameter_i32(glow::MAX_SAMPLES);
        let ok = max >= 4 && msaa_test(gl, 4);
        r.check("C8_msaa_4x", ok, format!("max_samples={max}"));
    }

    r.line(format!("INFO ASTC_LDR={}", exts.contains("GL_KHR_texture_compression_astc_ldr")));
    r.line("INFO ETC2=core in ES 3.0");
    r.line(format!("INFO ANISOTROPIC={}", exts.contains("GL_EXT_texture_filter_anisotropic")));

    if let Some(p) = program {
        gl.delete_program(p);
    }
}

// ------------------------------------------------------------------- app

struct App {
    out_dir: PathBuf,
    done: bool,
}

impl App {
    fn finish(&self, text: &str) {
        let path = self.out_dir.join("u9_probe.txt");
        match fs::write(&path, text) {
            Ok(()) => log_line(&format!("results written to {}", path.display())),
            Err(e) => log_line(&format!("could not write {}: {e}", path.display())),
        }
    }
}

impl ApplicationHandler for App {
    fn resumed(&mut self, el: &ActiveEventLoop) {
        if self.done {
            return;
        }
        self.done = true;
        let mut r = Report::default();

        let attrs = Window::default_attributes()
            .with_title("u9_probe")
            .with_inner_size(winit::dpi::LogicalSize::new(400.0, 240.0));
        let built = DisplayBuilder::new()
            .with_window_attributes(Some(attrs))
            .build(el, ConfigTemplateBuilder::new(), |mut configs| {
                configs.next().expect("no GL config available")
            });
        let (window, config) = match built {
            Ok((Some(w), c)) => (w, c),
            Ok((None, _)) => {
                r.line("[FAIL] window_path: no window was created");
                r.line("U9_VERDICT=STOP");
                self.finish(&r.text);
                el.exit();
                return;
            }
            Err(e) => {
                r.line(format!("[FAIL] window_path: display build failed: {e}"));
                r.line("U9_VERDICT=STOP");
                self.finish(&r.text);
                el.exit();
                return;
            }
        };

        let display = config.display();
        let handle = window.window_handle().ok().map(|h| h.as_raw());
        let es_attrs = ContextAttributesBuilder::new()
            .with_context_api(ContextApi::Gles(Some(Version::new(3, 0))))
            .build(handle);
        let gl33_attrs = ContextAttributesBuilder::new()
            .with_profile(GlProfile::Core)
            .with_context_api(ContextApi::OpenGl(Some(Version::new(3, 3))))
            .build(handle);

        // SAFETY: handle comes from a live window that outlives the context.
        let (not_current, got_es) = match unsafe { display.create_context(&config, &es_attrs) } {
            Ok(c) => (c, true),
            Err(es_err) => {
                r.line(format!("INFO GL ES 3.0 context failed ({es_err}); trying desktop GL 3.3 core"));
                match unsafe { display.create_context(&config, &gl33_attrs) } {
                    Ok(c) => (c, false),
                    Err(e) => {
                        r.line(format!("[FAIL] context: could not create any GL context: {e}"));
                        r.line("U9_VERDICT=STOP");
                        self.finish(&r.text);
                        el.exit();
                        return;
                    }
                }
            }
        };

        let surface_attrs = match window.build_surface_attributes(Default::default()) {
            Ok(a) => a,
            Err(e) => {
                r.line(format!("[FAIL] window_path: surface attributes failed: {e}"));
                r.line("U9_VERDICT=STOP");
                self.finish(&r.text);
                el.exit();
                return;
            }
        };
        // SAFETY: attributes were built from the live window above.
        let surface = match unsafe { display.create_window_surface(&config, &surface_attrs) } {
            Ok(s) => s,
            Err(e) => {
                r.line(format!("[FAIL] window_path: surface creation failed: {e}"));
                r.line("U9_VERDICT=STOP");
                self.finish(&r.text);
                el.exit();
                return;
            }
        };
        let context = match not_current.make_current(&surface) {
            Ok(c) => c,
            Err(e) => {
                r.line(format!("[FAIL] context: make_current failed: {e}"));
                r.line("U9_VERDICT=STOP");
                self.finish(&r.text);
                el.exit();
                return;
            }
        };

        r.line("[PASS] window_path: window, surface and context created through winit + glutin");

        // SAFETY: the context made current above is bound to this thread.
        let gl = unsafe {
            glow::Context::from_loader_function_cstr(|s| display.get_proc_address(s))
        };
        // SAFETY: same context, same thread.
        unsafe {
            probe(&gl, got_es, &mut r);
        }
        probe_sensors(&mut r);

        let verdict = r.verdict();
        r.line("== VERDICT ==");
        r.line(format!("FAILED_CHECKS={:?}", r.fails));
        r.line(format!("U9_VERDICT={verdict}"));
        self.finish(&r.text);

        // Visual result: green = no failures, orange = fallbacks, red = stop.
        let (cr, cg, cb) = match verdict {
            "CONTINUE" => (0.0, 0.8, 0.0),
            "CONTINUE_WITH_FALLBACKS" => (1.0, 0.6, 0.0),
            _ => (0.9, 0.0, 0.0),
        };
        // SAFETY: same context, same thread.
        unsafe {
            gl.bind_framebuffer(glow::FRAMEBUFFER, None);
            gl.clear_color(cr, cg, cb, 1.0);
            gl.clear(glow::COLOR_BUFFER_BIT);
        }
        let _ = surface.swap_buffers(&context);
        // Short hold only: blocking the loop for long risks an Android ANR.
        std::thread::sleep(Duration::from_secs(3));
        el.exit();
    }

    fn window_event(&mut self, _el: &ActiveEventLoop, _id: WindowId, _event: WindowEvent) {}
}

// ----------------------------------------------------------- entry points

/// Runs the probe with an already-built event loop.
pub fn run_with(event_loop: EventLoop<()>, out_dir: PathBuf) {
    let mut app = App { out_dir, done: false };
    if let Err(e) = event_loop.run_app(&mut app) {
        log_line(&format!("event loop error: {e}"));
    }
}

#[cfg(not(target_os = "android"))]
pub fn run_desktop() {
    let event_loop = EventLoop::new().expect("event loop");
    run_with(event_loop, PathBuf::from("."));
}

#[cfg(target_os = "android")]
#[no_mangle]
fn android_main(app: winit::platform::android::activity::AndroidApp) {
    use winit::platform::android::EventLoopBuilderExtAndroid;
    // External app-specific dir is browsable with a file manager on Android 10.
    let out_dir = app
        .external_data_path()
        .or_else(|| app.internal_data_path())
        .unwrap_or_else(|| PathBuf::from("/sdcard"));
    let _ = fs::create_dir_all(&out_dir);
    let event_loop = EventLoop::builder()
        .with_android_app(app)
        .build()
        .expect("event loop");
    run_with(event_loop, out_dir);
}

// Silence an unused-import warning on targets where Write is not needed.
#[allow(dead_code)]
fn _use_write(s: &mut String) {
    let _ = write!(s, "");
}
