//! Native GPU canvas. Keep each attached canvas on its window's UI thread.
use std::{collections::HashMap, ffi::c_void, ptr::NonNull};
pub use vello_gpu::{
    Image, ImageSource, Resources, Scene, TextureId, TextureRegion, kurbo, peniko,
};
use vello_gpu::{RenderSize, RenderTarget, RenderTargetConfig, Renderer, TextureBindings};
use wgpu::{Device, Queue, Texture, TextureFormat, TextureView};

#[derive(Clone, Copy)]
struct Handles {
    kind: u32,
    display: *mut c_void,
    window: NonNull<c_void>,
}

impl Handles {
    fn target(self) -> Result<wgpu::SurfaceTargetUnsafe, String> {
        #[cfg(not(target_vendor = "apple"))]
        use wgpu::rwh::*;
        #[cfg(not(target_vendor = "apple"))]
        let raw = |display, window| wgpu::SurfaceTargetUnsafe::RawHandle {
            raw_display_handle: Some(display),
            raw_window_handle: window,
        };
        match self.kind {
            #[cfg(target_vendor = "apple")]
            1 if self.display.is_null() => Ok(wgpu::SurfaceTargetUnsafe::CoreAnimationLayer(
                self.window.as_ptr(),
            )),
            #[cfg(target_os = "windows")]
            2 if !self.display.is_null() => {
                let mut handle = Win32WindowHandle::new(
                    std::num::NonZeroIsize::new(self.window.as_ptr() as isize).unwrap(),
                );
                handle.hinstance = std::num::NonZeroIsize::new(self.display as isize);
                Ok(raw(WindowsDisplayHandle::new().into(), handle.into()))
            }
            #[cfg(target_os = "linux")]
            3 => Ok(raw(
                WaylandDisplayHandle::new(
                    NonNull::new(self.display).ok_or("Missing Wayland display")?,
                )
                .into(),
                WaylandWindowHandle::new(self.window).into(),
            )),
            #[cfg(target_os = "linux")]
            4 => Ok(raw(
                XlibDisplayHandle::new(
                    Some(NonNull::new(self.display).ok_or("Missing X display")?),
                    0,
                )
                .into(),
                XlibWindowHandle::new(self.window.as_ptr() as _).into(),
            )),
            #[cfg(target_os = "android")]
            5 if self.display.is_null() => Ok(raw(
                AndroidDisplayHandle::new().into(),
                AndroidNdkWindowHandle::new(self.window).into(),
            )),
            _ => Err("Unsupported native canvas handle".into()),
        }
    }

    // Handles only enter the renderer through the unsafe attach contract.
    fn surface(self, instance: &wgpu::Instance) -> Result<wgpu::Surface<'static>, String> {
        unsafe { instance.create_surface_unsafe(self.target()?) }.map_err(|e| e.to_string())
    }
}

struct Window {
    surface: wgpu::Surface<'static>,
    instance: wgpu::Instance,
    handles: Handles,
    config: wgpu::SurfaceConfiguration,
    configured: bool,
}

impl Window {
    fn acquire(&mut self, device: &Device) -> Result<Option<wgpu::SurfaceTexture>, String> {
        use wgpu::CurrentSurfaceTexture::*;
        for _ in 0..2 {
            if !self.configured {
                self.surface.configure(device, &self.config);
                self.configured = true;
            }
            match self.surface.get_current_texture() {
                Success(frame) => return Ok(Some(frame)),
                Suboptimal(frame) => {
                    self.configured = false;
                    return Ok(Some(frame));
                }
                Timeout | Occluded => return Ok(None),
                Outdated => self.configured = false,
                Lost => {
                    self.configured = false;
                    self.surface = self.handles.surface(&self.instance)?;
                }
                Validation => return Err("Canvas surface validation failed".into()),
            }
        }
        Err("Canvas surface unavailable".into())
    }
}

enum Target {
    Window(Box<Window>),
    Offscreen(Texture),
}

pub struct Gpu {
    target: Target,
    device: Device,
    queue: Queue,
    renderer: Renderer,
    pub resources: Resources,
    bindings: TextureBindings,
    images: HashMap<u32, [u32; 2]>,
    depth: TextureView,
    size: [u16; 2],
}

fn surface_format(formats: &[TextureFormat]) -> Result<TextureFormat, String> {
    // Scene colors are already encoded. Avoid a second sRGB conversion.
    [TextureFormat::Bgra8Unorm, TextureFormat::Rgba8Unorm]
        .into_iter()
        .find(|f| formats.contains(f))
        .ok_or_else(|| "No supported canvas format".into())
}

impl Gpu {
    /// # Safety
    /// Supply valid native handles and keep them alive on the owning thread until drop.
    /// Use 1 for CAMetalLayer, 2 for HWND (display = HINSTANCE), 3 for wl_surface
    /// (display = wl_display), 4 for XID (display = Display*), 5 for ANativeWindow.
    /// Pass a null display on Apple and Android.
    pub async unsafe fn attach(
        kind: u32,
        display: *mut c_void,
        window: *mut c_void,
    ) -> Result<Self, String> {
        let handles = Handles {
            kind,
            display,
            window: NonNull::new(window).ok_or("Missing native window")?,
        };
        Self::create(Some(handles), 1, 1).await
    }

    pub async fn offscreen(width: u16, height: u16) -> Result<Self, String> {
        Self::create(None, width, height).await
    }

    async fn create(handles: Option<Handles>, width: u16, height: u16) -> Result<Self, String> {
        let instance = wgpu::Instance::default();
        let surface = handles.map(|h| h.surface(&instance)).transpose()?;
        let adapter = instance
            .request_adapter(&wgpu::RequestAdapterOptions {
                compatible_surface: surface.as_ref(),
                ..Default::default()
            })
            .await
            .map_err(|e| e.to_string())?;
        let (device, queue) = adapter
            .request_device(&Default::default())
            .await
            .map_err(|e| e.to_string())?;
        validate_size(&device, width, height)?;
        let (target, format) = if let Some((surface, handles)) = surface.zip(handles) {
            let mut config = surface
                .get_default_config(&adapter, width.into(), height.into())
                .ok_or("Unsupported canvas surface")?;
            let format = surface_format(&surface.get_capabilities(&adapter).formats)?;
            config.format = format;
            (
                Target::Window(Box::new(Window {
                    surface,
                    handles,
                    instance,
                    config,
                    configured: false,
                })),
                format,
            )
        } else {
            let format = TextureFormat::Rgba8Unorm;
            let texture = device.create_texture(&wgpu::TextureDescriptor {
                label: Some("Canvas offscreen"),
                size: wgpu::Extent3d {
                    width: width.into(),
                    height: height.into(),
                    depth_or_array_layers: 1,
                },
                mip_level_count: 1,
                sample_count: 1,
                dimension: wgpu::TextureDimension::D2,
                format,
                usage: wgpu::TextureUsages::RENDER_ATTACHMENT | wgpu::TextureUsages::COPY_SRC,
                view_formats: &[],
            });
            (Target::Offscreen(texture), format)
        };
        let (renderer, resources) = Renderer::new(
            &device,
            &queue,
            &RenderTargetConfig {
                width,
                height,
                format,
            },
        );
        let depth = renderer.create_depth_texture_view(&RenderSize { width, height });
        Ok(Self {
            target,
            device,
            queue,
            renderer,
            resources,
            bindings: TextureBindings::new(),
            images: HashMap::new(),
            depth,
            size: [width, height],
        })
    }

    pub fn image_size(&self, id: u32) -> Option<[u32; 2]> {
        self.images.get(&id).copied()
    }

    pub fn image(&mut self, id: u32, width: u32, height: u32, pixels: &[u8]) -> Result<(), String> {
        let key = vello_gpu::TextureId(id.into());
        if pixels.is_empty() && (width == 0 || height == 0) {
            self.images.remove(&id);
            self.bindings.remove(key);
            return Ok(());
        }
        let max = self.device.limits().max_texture_dimension_2d;
        if width == 0
            || height == 0
            || width > max
            || height > max
            || u64::from(width) * u64::from(height) * 4 != pixels.len() as u64
        {
            return Err("Invalid canvas image".into());
        }
        let size = wgpu::Extent3d {
            width,
            height,
            depth_or_array_layers: 1,
        };
        let texture = self.device.create_texture(&wgpu::TextureDescriptor {
            label: Some("Canvas image"),
            size,
            mip_level_count: 1,
            sample_count: 1,
            dimension: wgpu::TextureDimension::D2,
            format: wgpu::TextureFormat::Rgba8Unorm,
            usage: wgpu::TextureUsages::TEXTURE_BINDING | wgpu::TextureUsages::COPY_DST,
            view_formats: &[],
        });
        self.queue.write_texture(
            texture.as_image_copy(),
            pixels,
            wgpu::TexelCopyBufferLayout {
                offset: 0,
                bytes_per_row: Some(width * 4),
                rows_per_image: Some(height),
            },
            size,
        );
        self.bindings
            .insert(key, texture.create_view(&Default::default()));
        self.images.insert(id, [width, height]);
        Ok(())
    }

    pub fn submit(&mut self, scene: &Scene) -> Result<(), String> {
        let (width, height) = (scene.width(), scene.height());
        if self.size != [width, height] {
            let Target::Window(window) = &mut self.target else {
                return Err("Offscreen scene size mismatch".into());
            };
            validate_size(&self.device, width, height)?;
            window.config.width = width.into();
            window.config.height = height.into();
            window.configured = false;
            self.depth = self
                .renderer
                .create_depth_texture_view(&RenderSize { width, height });
            self.size = [width, height];
        }
        let (view, frame) = match &mut self.target {
            Target::Window(window) => {
                let Some(frame) = window.acquire(&self.device)? else {
                    return Ok(());
                };
                (frame.texture.create_view(&Default::default()), Some(frame))
            }
            Target::Offscreen(color) => (color.create_view(&Default::default()), None),
        };
        let mut encoder = self.device.create_command_encoder(&Default::default());
        self.renderer
            .render(
                scene,
                &mut self.resources,
                &mut encoder,
                RenderTarget {
                    view: &view,
                    depth_view: Some(&self.depth),
                },
                &self.bindings,
                Default::default(),
            )
            .map_err(|e| e.to_string())?;
        self.queue.submit([encoder.finish()]);
        if let Some(frame) = frame {
            self.queue.present(frame);
        }
        Ok(())
    }

    pub fn pixels(&self) -> Result<Vec<u8>, String> {
        let Target::Offscreen(color) = &self.target else {
            return Err("Only offscreen canvases support readback".into());
        };
        let bytes = color.width() * 4;
        let stride = bytes.next_multiple_of(wgpu::COPY_BYTES_PER_ROW_ALIGNMENT);
        let buffer = self.device.create_buffer(&wgpu::BufferDescriptor {
            label: Some("Canvas comparison"),
            size: u64::from(stride) * u64::from(color.height()),
            usage: wgpu::BufferUsages::COPY_DST | wgpu::BufferUsages::MAP_READ,
            mapped_at_creation: false,
        });
        let mut encoder = self.device.create_command_encoder(&Default::default());
        encoder.copy_texture_to_buffer(
            color.as_image_copy(),
            wgpu::TexelCopyBufferInfo {
                buffer: &buffer,
                layout: wgpu::TexelCopyBufferLayout {
                    offset: 0,
                    bytes_per_row: Some(stride),
                    rows_per_image: None,
                },
            },
            color.size(),
        );
        self.queue.submit([encoder.finish()]);
        let (tx, rx) = std::sync::mpsc::channel();
        buffer
            .slice(..)
            .map_async(wgpu::MapMode::Read, move |result| {
                let _ = tx.send(result);
            });
        self.device
            .poll(wgpu::PollType::wait_indefinitely())
            .map_err(|e| e.to_string())?;
        rx.recv()
            .map_err(|e| e.to_string())?
            .map_err(|e| e.to_string())?;
        let pixels = buffer
            .slice(..)
            .get_mapped_range()
            .map_err(|e| e.to_string())?
            .chunks_exact(stride as usize)
            .flat_map(|row| row[..bytes as usize].iter().copied())
            .collect();
        buffer.unmap();
        Ok(pixels)
    }
}

fn validate_size(device: &Device, width: u16, height: u16) -> Result<(), String> {
    if width == 0
        || height == 0
        || u32::from(width.max(height)) > device.limits().max_texture_dimension_2d
    {
        return Err("Invalid canvas dimensions".into());
    }
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn select_only_formats_that_preserve_scene_colors() {
        use TextureFormat::*;
        assert_eq!(
            surface_format(&[Bgra8UnormSrgb, Rgba8Unorm]),
            Ok(Rgba8Unorm)
        );
        assert_eq!(surface_format(&[Rgba8Unorm, Bgra8Unorm]), Ok(Bgra8Unorm));
        assert!(surface_format(&[Rgba8UnormSrgb]).is_err());
    }

    #[test]
    fn reject_missing_window_and_unknown_type() {
        let null = std::ptr::null_mut();
        assert!(pollster::block_on(unsafe { Gpu::attach(1, null, null) }).is_err());
        let handles = Handles {
            kind: 0,
            display: null,
            window: NonNull::dangling(),
        };
        assert!(handles.target().is_err());
    }

    #[test]
    #[ignore = "requires a native GPU"]
    fn offscreen_rows_and_texture_ownership() {
        let mut gpu = pollster::block_on(Gpu::offscreen(71, 35)).unwrap();
        assert!(gpu.submit(&Scene::new(72, 35)).is_err());
        let mut scene = Scene::new(71, 35);
        scene.set_paint(peniko::Color::from_rgb8(255, 0, 0));
        scene.fill_rect(&kurbo::Rect::new(0., 0., 71., 35.));
        gpu.submit(&scene).unwrap();
        assert_eq!(gpu.pixels().unwrap(), [255, 0, 0, 255].repeat(71 * 35));
        gpu.image(42, 2, 2, &[255; 16]).unwrap();
        assert!(gpu.image(42, 3, 2, &[0; 16]).is_err());
        assert_eq!(gpu.image_size(42), Some([2, 2]));
        gpu.image(42, 1, 1, &[0; 4]).unwrap();
        assert_eq!(gpu.image_size(42), Some([1, 1]));
        gpu.image(42, 0, 0, &[]).unwrap();
        assert!(gpu.image_size(42).is_none());
    }
}
