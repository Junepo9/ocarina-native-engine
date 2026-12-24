//! SPIKE (THROWAWAY): desktop entry point for the U9 probe.

#[cfg(not(target_os = "android"))]
fn main() {
    u9_probe::run_desktop();
}

// On Android the entry point is android_main in the library crate.
#[cfg(target_os = "android")]
fn main() {}
