import UIKit

private let warmup = 20
private let samples = 120

// Independently lay out the same 60 paragraphs as the Eidos resize fixture.
private final class NativeList: UIScrollView {
  let labels = (0..<60).map { index in
    let label = UILabel()
    label.numberOfLines = 0
    label.font = .preferredFont(forTextStyle: .body)
    label.adjustsFontForContentSizeCategory = true
    label.text = String(format: "Report %03d / revision 000000. The latest measurements cover layout, input handling and changes to visible rows. Each label wraps across multiple lines as the window narrows. The next sample tracks changes across all visible items.\nDetails for this entry include the sample period, the current value and the previous reading.", index)
    return label
  }
  override init(frame: CGRect) {
    super.init(frame: frame)
    contentInsetAdjustmentBehavior = .never
    for label in labels { addSubview(label) }
  }
  required init?(coder: NSCoder) { fatalError() }
  func arrange(_ width: CGFloat) {
    frame.size.width = width
    var y: CGFloat = 0
    for label in labels {
      let height = ceil(label.sizeThatFits(CGSize(width: width, height: .greatestFiniteMagnitude)).height)
      label.frame = CGRect(x: 0, y: y, width: width, height: height)
      y += height
    }
    contentSize = CGSize(width: width, height: y)
  }
}

private final class SurfaceRunner: UIViewController {
  private let container = UIView()
  private let query = UITextField()
  private let button = UIButton(type: .system)
  private var host: EidosHost?
  private var list: NativeList?
  private var rowIDs = [UInt32: ObjectIdentifier]()
  private var link: CADisplayLink!
  private var output: FileHandle!
  private var run = 0
  private var frame = 0
  private var previous: UInt64 = 0
  private var ns = [UInt64](), gap = [UInt64](), late = [UInt64]()
  private var native: Bool { run == 16 }
  private var embedded: Bool { run >= 8 && !native }
  private var kind: Int { native ? 2 : run % 8 }
  private var origin: CGPoint { embedded ? CGPoint(x: 250, y: 60) : .zero }

  override func viewDidLoad() {
    super.viewDidLoad()
    view.backgroundColor = .systemBackground
    view.addSubview(container)
    query.frame = CGRect(x: 20, y: 60, width: 200, height: 44)
    query.borderStyle = .roundedRect
    query.text = "Shared project"
    button.frame = CGRect(x: 20, y: 120, width: 140, height: 44)
    button.setTitle("Show all", for: .normal)
    let path = FileManager.default.urls(for: .documentDirectory, in: .userDomainMask)[0]
      .appendingPathComponent("results.jsonl")
    try! Data().write(to: path, options: .atomic)
    output = try! FileHandle(forWritingTo: path)
    ns.reserveCapacity(samples)
    gap.reserveCapacity(samples)
    late.reserveCapacity(samples)
  }

  override func viewDidAppear(_ animated: Bool) {
    super.viewDidAppear(animated)
    guard link == nil else { return }
    prepare()
    link = CADisplayLink(target: self, selector: #selector(tick(_:)))
    link.preferredFrameRateRange = CAFrameRateRange(minimum: 120, maximum: 120, preferred: 120)
    link.add(to: .main, forMode: .common)
  }

  override func viewDidLayoutSubviews() {
    super.viewDidLayoutSubviews()
    fit()
  }

  private func fit() {
    let safe = view.safeAreaLayoutGuide.layoutFrame
    let logical = embedded ? CGSize(width: 1080, height: 720) : CGSize(width: 800, height: 600)
    let scale = min(safe.width / logical.width, safe.height / logical.height)
    container.bounds.size = logical
    container.center = CGPoint(x: safe.midX, y: safe.midY)
    container.transform = CGAffineTransform(scaleX: scale, y: scale)
  }

  private func prepare() {
    frame = 0
    ns.removeAll(keepingCapacity: true)
    gap.removeAll(keepingCapacity: true)
    late.removeAll(keepingCapacity: true)
    fit()
    if embedded && query.superview == nil {
      container.addSubview(query)
      container.addSubview(button)
    }
    let rect = CGRect(origin: origin, size: CGSize(width: 800, height: 600))
    if native {
      query.removeFromSuperview()
      button.removeFromSuperview()
      let scroll = NativeList(frame: rect)
      container.addSubview(scroll)
      scroll.arrange(800)
      list = scroll
    } else {
      let surface = EidosHost(application: perf_create(UInt32(kind))!, registry: EidosNativeRegistry())
      host = surface
      surface.root.frame = rect
      container.addSubview(surface.root)
      surface.lifecycle(UInt32(EIDOS_LAUNCH))
      surface.flush()
      if kind == 3 { rowIDs = surface.views.mapValues(ObjectIdentifier.init) }
      precondition(surface.views.count == [1002, 502, 63, 204, 61, 2, 2, 103][kind])
    }
    container.layoutIfNeeded()
  }

  @objc private func tick(_ link: CADisplayLink) {
    let arrival = DispatchTime.now().uptimeNanoseconds
    let spacing = arrival - previous
    previous = arrival
    let width: CGFloat = kind == 2 ? CGFloat(640 + abs(frame % 80 - 40) * 4) : 800
    let start = DispatchTime.now().uptimeNanoseconds
    if let host {
      if kind == 2 {
        host.root.frame.size.width = width
      } else if kind == 6 {
        precondition(perf_drag(host.app, frame == 0 ? 0 : 1, UInt32(frame)) == 1)
      } else {
        _ = perf_tick(UInt32(frame))
      }
      host.flush()
    } else {
      list!.arrange(width)
    }
    container.layoutIfNeeded()
    let end = DispatchTime.now().uptimeNanoseconds
    // Deadline slack is based on callback completion. It cannot establish physical scanout.
    let lateness = max(0, CACurrentMediaTime() - link.targetTimestamp)
    if frame >= warmup {
      ns.append(end - start)
      gap.append(spacing)
      late.append(UInt64(lateness * 1e9))
    }
    verify(width)
    frame += 1
    if frame == warmup + samples { finish() }
  }

  private func verify(_ width: CGFloat) {
    if embedded {
      precondition(query.superview === container && button.superview === container)
      precondition(query.text == "Shared project" && button.currentTitle == "Show all")
      precondition(query.frame.maxX < origin.x && button.frame.maxX < origin.x)
    }
    if let host {
      precondition(host.root.window != nil && host.root.frame.origin == origin)
      precondition(host.root.bounds.size == CGSize(width: width, height: 600))
      switch kind {
      case 0:
        if frame == 0 { precondition((host.views[2] as? UILabel)?.text == "001") }
      case 1:
        precondition(abs(host.views[2]!.alpha - CGFloat(0.2 + 0.75 * (1 - abs(Double(frame) / 120 - 1)))) < 0.001)
      case 2:
        precondition(host.views[3]?.frame.width == width)
      case 3:
        precondition(rowIDs == host.views.mapValues(ObjectIdentifier.init))
      case 4:
        if frame == warmup { precondition(host.views[2]!.frame.minX > 0) }
      case 5:
        precondition(host.views.count == (frame.isMultiple(of: 2) ? 104 : 2))
      case 6:
        let canvas = host.views[1] as! NativeCanvas
        let x = CGFloat(160 + 135 * sin(Float(frame) * 0.055)) - 12
        precondition(abs(canvas.drawing.commands[1].args[0] - x) < 0.01)
      case 7:
        if frame == 0 { precondition((host.views[3] as? UILabel)?.text?.contains("revision 000001") == true) }
      default: break
      }
    } else {
      precondition(list!.labels.last!.frame.width == width && list!.contentSize.height > 600)
    }
  }

  private func finish() {
    let record: [String: Any] = [
      "kind": kind, "embedded": embedded, "native": native,
      "ns": ns, "gap": gap, "late": late,
      "requestedHz": 120, "maxHz": view.window!.windowScene!.screen.maximumFramesPerSecond,
      "scale": container.transform.a, "warmup": warmup
    ]
    var data = try! JSONSerialization.data(withJSONObject: record)
    data.append(10)
    try! output.write(contentsOf: data)
    if let host {
      if kind == 6 { precondition(perf_drag(host.app, 2, UInt32(frame)) == 1) }
      precondition(host.close() == nil)
      self.host = nil
    }
    run += 1
    if run < 17 { prepare() }
    else {
      link.invalidate()
      try! output.close()
    }
  }
}

final class EidosSceneDelegate: UIResponder, UIWindowSceneDelegate {
  var window: UIWindow?
  func scene(_ scene: UIScene, willConnectTo session: UISceneSession,
             options connectionOptions: UIScene.ConnectionOptions) {
    guard let scene = scene as? UIWindowScene else { return }
    let window = UIWindow(windowScene: scene)
    window.rootViewController = SurfaceRunner()
    self.window = window
    window.makeKeyAndVisible()
  }
}

final class AppDelegate: UIResponder, UIApplicationDelegate {}
UIApplicationMain(CommandLine.argc, CommandLine.unsafeArgv, nil, NSStringFromClass(AppDelegate.self))
