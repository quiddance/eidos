//! Development-only transport between a Gallery catalog and native device controls.
#[cfg(feature = "device")]
mod device;
#[cfg(feature = "host")]
pub mod host;
#[cfg(feature = "device")]
mod transport;
pub mod wire;
