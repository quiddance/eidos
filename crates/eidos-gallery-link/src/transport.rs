//! The development receiver listens only on loopback. USB forwarding is
//! established by the CLI, which authenticates each new connection.
use crate::wire::{self, Input, Update};
use hmac::{Hmac, Mac};
use sha2::Sha256;
use std::{
    ffi::c_void,
    fs::File,
    io::{self, Read, Write},
    net::{Shutdown, TcpListener, TcpStream},
    sync::{mpsc, Arc, Mutex, Weak},
    thread,
    time::Duration,
};

type Wake = unsafe extern "C" fn(*mut c_void);
type Mac256 = Hmac<Sha256>;
const MAGIC: &[u8] = b"EIDOGAL1";
const TIMEOUT: Duration = Duration::from_secs(5);

#[derive(Default)]
struct Shared {
    wake: Mutex<Option<(Wake, usize)>>,
    writer: Mutex<Option<mpsc::SyncSender<Input>>>,
    socket: Mutex<Option<TcpStream>>,
}

impl Shared {
    fn notify(&self) {
        let wake = self.wake.lock().unwrap();
        if let Some((callback, context)) = *wake {
            // SAFETY: the native host owns this context until clear_waker returns.
            unsafe { callback(context as *mut c_void) }
        }
    }
}

pub struct Link {
    shared: Arc<Shared>,
    incoming: mpsc::Receiver<Option<Update>>,
}

impl Link {
    pub fn start() -> Self {
        let shared = Arc::new(Shared::default());
        let (tx, incoming) = mpsc::sync_channel(8);
        if let (Some(port), Some(secret)) = (
            option_env!("EIDOS_GALLERY_PORT"),
            option_env!("EIDOS_GALLERY_SECRET"),
        ) {
            let weak = Arc::downgrade(&shared);
            thread::spawn(move || {
                let Ok(listener) = TcpListener::bind(("127.0.0.1", port.parse::<u16>().unwrap()))
                else {
                    eprintln!("Gallery could not bind its preview port");
                    return;
                };
                if listener.set_nonblocking(true).is_err() {
                    return;
                }
                while weak.strong_count() > 0 {
                    match listener.accept() {
                        Ok((stream, _)) => {
                            let _ = serve(stream, secret.as_bytes(), &weak, &tx);
                            if let Some(state) = weak.upgrade() {
                                let connected = state.writer.lock().unwrap().take().is_some();
                                state.socket.lock().unwrap().take();
                                if connected && tx.send(None).is_ok() {
                                    state.notify();
                                }
                            }
                        }
                        Err(_) => thread::sleep(Duration::from_millis(100)),
                    }
                }
            });
        }
        Self { shared, incoming }
    }

    pub fn set_waker(&self, wake: Option<(Wake, *mut c_void)>) {
        // The same lock spans the callback, so clearing waits for in-flight calls.
        *self.shared.wake.lock().unwrap() = wake.map(|(f, ctx)| (f, ctx as usize));
    }

    pub fn take(&self) -> Vec<Option<Update>> {
        self.incoming.try_iter().take(8).collect()
    }

    pub fn send(&self, input: Input) {
        if let Some(writer) = self.shared.writer.lock().unwrap().as_ref() {
            if writer.try_send(input).is_err() {
                // Resync from a full tree on reconnect instead of silently losing edits.
                self.disconnect();
            }
        }
    }

    fn disconnect(&self) {
        if let Some(socket) = self.shared.socket.lock().unwrap().as_ref() {
            let _ = socket.shutdown(Shutdown::Both);
        }
    }
}

impl Drop for Link {
    fn drop(&mut self) {
        self.set_waker(None);
        self.disconnect();
    }
}

fn invalid<T>(_: T) -> io::Error {
    io::Error::new(io::ErrorKind::InvalidData, "invalid Gallery packet")
}

fn mac(key: &[u8], parts: &[&[u8]]) -> Mac256 {
    let mut hash = Mac256::new_from_slice(key).unwrap();
    for part in parts {
        hash.update(part);
    }
    hash
}

fn handshake(socket: &mut TcpStream, key: &[u8]) -> io::Result<[u8; 32]> {
    let mut nonce = [0; 32];
    File::open("/dev/urandom")?.read_exact(&mut nonce)?;
    socket.write_all(MAGIC)?;
    socket.write_all(&nonce)?;
    let mut peer = [0; 32];
    let mut tag = [0; 32];
    socket.read_exact(&mut peer)?;
    socket.read_exact(&mut tag)?;
    mac(key, &[b"host", &nonce, &peer])
        .verify_slice(&tag)
        .map_err(invalid)?;
    socket.write_all(
        &mac(key, &[b"device", &nonce, &peer])
            .finalize()
            .into_bytes(),
    )?;
    Ok(mac(key, &[b"session", &nonce, &peer])
        .finalize()
        .into_bytes()
        .into())
}

fn serve(
    mut socket: TcpStream,
    secret: &[u8],
    weak: &Weak<Shared>,
    tx: &mpsc::SyncSender<Option<Update>>,
) -> io::Result<()> {
    socket.set_nonblocking(false)?;
    socket.set_nodelay(true)?;
    socket.set_read_timeout(Some(TIMEOUT))?;
    socket.set_write_timeout(Some(TIMEOUT))?;
    let key = handshake(&mut socket, secret)?;
    socket.set_read_timeout(None)?;
    let (send, rx) = mpsc::sync_channel(256);
    let Some(state) = weak.upgrade() else {
        return Ok(());
    };
    *state.socket.lock().unwrap() = Some(socket.try_clone()?);
    *state.writer.lock().unwrap() = Some(send);
    drop(state);
    let mut out = socket.try_clone()?;
    thread::spawn(move || {
        if transmit(&mut out, &key, rx).is_err() {
            let _ = out.shutdown(Shutdown::Both);
        }
    });
    for seq in 0u64.. {
        let mut len = [0; 4];
        socket.read_exact(&mut len)?;
        let size = u32::from_le_bytes(len) as usize;
        if size > wire::LIMIT {
            return Err(invalid(size));
        }
        let mut payload = vec![0; size];
        let mut tag = [0; 32];
        socket.read_exact(&mut payload)?;
        socket.read_exact(&mut tag)?;
        mac(&key, &[b"update", &seq.to_le_bytes(), &len, &payload])
            .verify_slice(&tag)
            .map_err(invalid)?;
        let update = wire::decode(&payload).map_err(invalid)?;
        tx.send(Some(update)).map_err(invalid)?;
        let Some(state) = weak.upgrade() else { break };
        state.notify();
    }
    Ok(())
}

fn transmit(socket: &mut TcpStream, key: &[u8], rx: mpsc::Receiver<Input>) -> io::Result<()> {
    for (seq, input) in (0u64..).zip(rx) {
        let mut data = wire::encode(&input).map_err(invalid)?;
        let len = (data.len() as u32).to_le_bytes();
        let tag = mac(key, &[b"input", &seq.to_le_bytes(), &len, &data])
            .finalize()
            .into_bytes();
        data.extend_from_slice(&tag);
        socket.write_all(&len)?;
        socket.write_all(&data)?;
    }
    Ok(())
}
