import UIKit
import UIKit.UIGestureRecognizerSubclass
import CoreText
import WebKit

@main
final class AppDelegate: UIResponder, UIApplicationDelegate {
  var window: UIWindow?

  func application(_ application: UIApplication, didFinishLaunchingWithOptions options: [UIApplication.LaunchOptionsKey: Any]?) -> Bool {
    window = UIWindow(frame: UIScreen.main.bounds)
    window?.rootViewController = HostController()
    window?.makeKeyAndVisible()
    return true
  }
}

final class HostController: UIViewController, RCXViews, UIScrollViewDelegate, WKNavigationDelegate, UITextViewDelegate {
  private var views: [Int32: UIView] = [:]
  private var nodeStates: [Int32: UInt8] = [:]
  private lazy var bridge = RCXBridge(views: self)
  private lazy var modules: Modules = {
    let modules = Modules()
    modules.later = { [weak self] background, call, replies in
      self?.bridge.reply(background, call: call, replies: replies)
    }
    return modules
  }()
  private var started = false
  private let root = UIView()
  private var scrollers: Set<Int32> = []
  private var disabled: Set<Int32> = []
  private var sources: [Int32: String] = [:]
  private var effects: [Int32: Effects] = [:]
  private let images = NSCache<NSString, UIImage>()

  override func viewDidLoad() {
    super.viewDidLoad()
    view.backgroundColor = .white
    root.clipsToBounds = true
    root.translatesAutoresizingMaskIntoConstraints = false
    view.addSubview(root)
    NSLayoutConstraint.activate([
      root.topAnchor.constraint(equalTo: view.safeAreaLayoutGuide.topAnchor),
      root.leadingAnchor.constraint(equalTo: view.safeAreaLayoutGuide.leadingAnchor),
      root.trailingAnchor.constraint(equalTo: view.safeAreaLayoutGuide.trailingAnchor),
      root.bottomAnchor.constraint(equalTo: view.keyboardLayoutGuide.topAnchor)
    ])
  }

  override var preferredStatusBarStyle: UIStatusBarStyle { .darkContent }

  override func viewDidLayoutSubviews() {
    super.viewDidLayoutSubviews()
    if root.bounds.isEmpty { return }
    if started {
      syncViewportPrefs()
      return bridge.resize(root.bounds.size)
    }
    started = true
    views[0] = root
    _ = modules
    bridge.start(bundle("main"), background: bundle("background"), size: root.bounds.size)
    syncViewportPrefs()
  }

  override func traitCollectionDidChange(_ previous: UITraitCollection?) {
    super.traitCollectionDidChange(previous)
    if started { syncViewportPrefs() }
  }

  private func syncViewportPrefs() {
    bridge.setDarkMode(traitCollection.userInterfaceStyle == .dark)
    let scale = Float(UIFontMetrics.default.scaledValue(for: 16.0) / 16.0)
    bridge.setViewportPrefs(UIAccessibility.isReduceMotionEnabled, canHover: false, finePointer: false, fontScale: scale > 0 ? scale : 1.0)
  }

  private func updateNodeState(_ ident: Int32, flag: UInt8, on: Bool) {
    let prev = nodeStates[ident] ?? 0
    let next = on ? (prev | flag) : (prev & ~flag)
    if next == prev { return }
    nodeStates[ident] = next
    bridge.setNodeState(ident, state: next)
  }

  private func bundle(_ name: String) -> String {
    let url = Bundle.main.url(forResource: name, withExtension: "js")!
    return try! String(contentsOf: url, encoding: .utf8)
  }

  func fetchStylesheet(_ url: String) -> String? {
    if url.isEmpty || url.hasPrefix("http://") || url.hasPrefix("https://") { return nil }
    let clean = url.hasPrefix("/") ? String(url.dropFirst()) : url
    let nsPath = clean as NSString
    let ext = nsPath.pathExtension.isEmpty ? nil : nsPath.pathExtension
    let base = ext != nil ? nsPath.deletingPathExtension : clean
    let fileURL = Bundle.main.url(forResource: base, withExtension: ext)
    guard let fileURL else { return nil }
    return try? String(contentsOf: fileURL, encoding: .utf8)
  }

  func registerFont(_ family: String, src: String, weight: String, style: String) {
    guard let start = src.range(of: "url("),
          let end = src[start.upperBound...].firstIndex(of: ")") else { return }
    let rawPath = src[start.upperBound..<end]
      .trimmingCharacters(in: CharacterSet(charactersIn: " \"'"))
    if rawPath.isEmpty || rawPath.hasPrefix("http://") || rawPath.hasPrefix("https://") { return }
    let clean = rawPath.hasPrefix("/") ? String(rawPath.dropFirst()) : rawPath
    let nsPath = clean as NSString
    let ext = nsPath.pathExtension.isEmpty ? nil : nsPath.pathExtension
    let base = ext != nil ? nsPath.deletingPathExtension : clean
    guard let fontURL = Bundle.main.url(forResource: base, withExtension: ext) else { return }
    CTFontManagerRegisterFontsForURL(fontURL as CFURL, .process, nil)
  }

  func releaseRef(_ background: Bool, module: String, refId: String) {
    modules.releaseRef(refId)
  }

  func callRef(_ background: Bool, module: String, refId: String, method: String, args: [Any]) -> Any? {
    do {
      return try modules.callRefDirect(refId, method: method, args: args)
    } catch {
      return nil
    }
  }

  func invoke(_ background: Bool, call: Int32, module: String, method: String, args: String) -> String {
    if module == "$system", method == "openUrl", let url = URL(string: args) {
      DispatchQueue.main.async { UIApplication.shared.open(url) }
      return "[[0,null]]"
    }
    return modules.invoke(background: background, call: call, name: module, method: method, args: args)
  }

  func create(_ ident: Int32, type: String) {
    let made: UIView
    switch type {
    case "scroll":
      let scroll = UIScrollView()
      scroll.delegate = self
      scroll.tag = Int(ident)
      made = scroll
    case "image":
      let picture = Picture()
      picture.clipsToBounds = true
      made = picture
    case "webview":
      let web = WKWebView()
      web.navigationDelegate = self
      web.tag = Int(ident)
      made = web
    case "text":
      let label = UILabel()
      label.numberOfLines = 0
      made = label
    case "textbox":
      let field = UITextField()
      field.addAction(UIAction { [weak self, weak field] _ in
        let data = try! JSONSerialization.data(withJSONObject: field?.text ?? "", options: .fragmentsAllowed)
        self?.bridge.event(ident, name: "change", json: String(decoding: data, as: UTF8.self))
      }, for: .editingChanged)
      field.addAction(UIAction { [weak self] _ in self?.updateNodeState(ident, flag: 1 << 1, on: true) }, for: .editingDidBegin)
      field.addAction(UIAction { [weak self] _ in self?.updateNodeState(ident, flag: 1 << 1, on: false) }, for: .editingDidEnd)
      made = field
    default: made = UIView()
    }
    views[ident] = made
  }

  private func color(_ value: Any?) -> UIColor? {
    guard let text = value as? String, let rgba = UInt32(text.dropFirst(), radix: 16) else { return nil }
    let part = { (shift: UInt32) in CGFloat((rgba >> shift) & 255) / 255 }
    return UIColor(red: part(24), green: part(16), blue: part(8), alpha: part(0))
  }

  private func traits(for role: String?) -> UIAccessibilityTraits {
    switch role {
    case "button", "imagebutton": return .button
    case "link": return .link
    case "search": return .searchField
    case "image": return .image
    case "text": return .staticText
    case "header": return .header
    case "summary": return .summaryElement
    default: return []
    }
  }

  func update(_ ident: Int32, props json: String) {
    guard let view = views[ident], let props = try? JSONSerialization.jsonObject(with: Data(json.utf8)) as? [String: Any] else { return }
    var seen: Set<String> = []
    let read = { (key: String) -> Any? in
      seen.insert(key)
      return props[key]
    }
    let number = { (key: String) in (read(key) as? NSNumber).map { CGFloat(truncating: $0) } }
    view.backgroundColor = color(read("backgroundColor"))
    view.layer.cornerRadius = number("borderRadius") ?? 0
    view.layer.borderWidth = number("borderWidth") ?? 0
    view.layer.borderColor = (color(read("borderColor")) ?? .black).cgColor
    view.alpha = number("opacity") ?? 1
    view.isHidden = read("display") as? String == "none"
    let hidden = read("overflow") as? String == "hidden"
    if hidden { view.clipsToBounds = true } else if type(of: view) == UIView.self && ident != 0 { view.clipsToBounds = false }
    let effect = Effects(
      transform: read("transform") as? String ?? "",
      clip: read("clipPath") as? String ?? "",
      mask: read("maskImage") as? String ?? "",
      origin: read("transformOrigin") as? String ?? "",
      shadow: read("boxShadow") as? String ?? "",
      image: read("backgroundImage") as? String ?? "",
      filter: read("filter") as? String ?? "",
      backdrop: read("backdropFilter") as? String ?? "",
      props: props)
    effects[ident] = effect
    effect.apply(to: view)

    let a11yState = read("accessibilityState") as? [String: Any]
    let isDisabled = (read("disabled") as? Bool == true) || (a11yState?["disabled"] as? Bool == true)
    if isDisabled { disabled.insert(ident) } else { disabled.remove(ident) }
    if let control = view as? UIControl { control.isEnabled = !isDisabled }

    let family = (read("fontFamily") as? String ?? "").split(separator: ",").first.map { $0.trimmingCharacters(in: CharacterSet(charactersIn: " \"'")) } ?? ""
    let face = { (size: CGFloat, weight: UIFont.Weight) -> UIFont in
      let system = UIFont.systemFont(ofSize: size, weight: weight)
      if family == "monospace" { return UIFont.monospacedSystemFont(ofSize: size, weight: weight) }
      if family == "serif", let serif = system.fontDescriptor.withDesign(.serif) { return UIFont(descriptor: serif, size: size) }
      return UIFont(name: family, size: size) ?? system
    }
    let font = face(number("fontSize") ?? 16, (number("fontWeight") ?? 400) >= 600 ? .semibold : .regular)
    let ink = color(read("color")) ?? .black
    let align = read("textAlign") as? String
    let alignment: NSTextAlignment = align == "center" ? .center : align == "right" ? .right : .natural
    if let label = view as? UILabel {
      if let runs = read("runs") as? [[String: Any]], !runs.isEmpty {
        let attributed = NSMutableAttributedString()
        for run in runs {
          let piece = run["text"] as? String ?? ""
          let runFont = face(
            (run["fontSize"] as? NSNumber).map { CGFloat(truncating: $0) } ?? (number("fontSize") ?? 16),
            ((run["fontWeight"] as? NSNumber).map { CGFloat(truncating: $0) } ?? (number("fontWeight") ?? 400)) >= 600 ? .semibold : .regular
          )
          let runColor = color(run["color"]) ?? ink
          var attributes: [NSAttributedString.Key: Any] = [.font: runFont, .foregroundColor: runColor]
          if run["fontStyle"] as? String == "italic", let slanted = runFont.fontDescriptor.withSymbolicTraits(.traitItalic) {
            attributes[.font] = UIFont(descriptor: slanted, size: runFont.pointSize)
          }
          let decoration = run["textDecorationLine"] as? String ?? ""
          if decoration.contains("underline") { attributes[.underlineStyle] = NSUnderlineStyle.single.rawValue }
          if decoration.contains("line-through") { attributes[.strikethroughStyle] = NSUnderlineStyle.single.rawValue }
          if let spacing = run["letterSpacing"] as? NSNumber { attributes[.kern] = CGFloat(truncating: spacing) }
          attributed.append(NSAttributedString(string: piece, attributes: attributes))
        }
        label.attributedText = attributed
      } else {
        label.text = read("text") as? String
        label.font = font
        label.textColor = ink
      }
      label.textAlignment = alignment
      if let line = number("lineHeight"), line > 0, let current = label.attributedText {
        let paragraph = NSMutableParagraphStyle()
        let height = line < 4 ? line * (number("fontSize") ?? 16) : line
        paragraph.minimumLineHeight = height
        paragraph.maximumLineHeight = height
        paragraph.alignment = alignment
        let spaced = NSMutableAttributedString(attributedString: current)
        spaced.addAttribute(.paragraphStyle, value: paragraph, range: NSRange(location: 0, length: spaced.length))
        label.attributedText = spaced
      }
    }
    let wantsMultiline = read("multiline") as? Bool == true
    if wantsMultiline, view is UITextField {
      let area = UITextView(frame: view.frame)
      area.tag = Int(ident)
      area.delegate = self
      if let parent = view.superview, let idx = parent.subviews.firstIndex(of: view) {
        view.removeFromSuperview()
        parent.insertSubview(area, at: idx)
      }
      views[ident] = area
      return update(ident, props: json)
    } else if !wantsMultiline, view is UITextView {
      let field = UITextField(frame: view.frame)
      field.addAction(UIAction { [weak self, weak field] _ in
        let data = try! JSONSerialization.data(withJSONObject: field?.text ?? "", options: .fragmentsAllowed)
        self?.bridge.event(ident, name: "change", json: String(decoding: data, as: UTF8.self))
      }, for: .editingChanged)
      if let parent = view.superview, let idx = parent.subviews.firstIndex(of: view) {
        view.removeFromSuperview()
        parent.insertSubview(field, at: idx)
      }
      views[ident] = field
      return update(ident, props: json)
    }
    if let field = views[ident] as? UITextField {
      let next = read("value") as? String ?? ""
      if field.text != next { field.text = next }
      field.placeholder = read("placeholder") as? String
      field.font = font
      field.textColor = ink
      field.textAlignment = alignment
      field.leftView = UIView(frame: CGRect(x: 0, y: 0, width: number("paddingLeft") ?? 0, height: 1))
      field.leftViewMode = .always
    }
    if let area = views[ident] as? UITextView {
      let next = read("value") as? String ?? ""
      if area.text != next { area.text = next }
      area.font = font
      area.textColor = ink
      area.textAlignment = alignment
      area.isEditable = !isDisabled
    }
    if read("scrollable") as? Bool == true { scrollers.insert(ident) }
    if let scroll = views[ident] as? UIScrollView {
      let horizontal = read("horizontal") as? Bool == true
      scroll.alwaysBounceHorizontal = horizontal
      scroll.alwaysBounceVertical = !horizontal
    }
    if let picture = view as? Picture {
      let fit = read("objectFit") as? String
      picture.layer.contentsGravity = fit == "contain" ? .resizeAspect : fit == "fill" ? .resize : .resizeAspectFill
      load(ident, into: picture, source: read("src") as? String ?? "")
    }
    if let web = view as? WKWebView {
      let js = read("javaScriptEnabled") as? Bool ?? true
      web.configuration.defaultWebpagePreferences.allowsContentJavaScript = js
      let html = read("html") as? String ?? ""
      let src = read("src") as? String ?? ""
      let key = html.isEmpty ? "src:\(src)" : "html:\(src)\0\(html)"
      if sources[ident] != key {
        sources[ident] = key
        if !html.isEmpty {
          web.loadHTMLString(html, baseURL: URL(string: src))
        } else if let url = URL(string: src), !src.isEmpty {
          web.load(URLRequest(url: url))
        }
      }
    }
    if let checked = read("checked") as? Bool { view.accessibilityValue = checked ? "on" : "off" }
    let presses = view.gestureRecognizers?.filter { $0 is Press } ?? []
    if read("pressable") as? Bool != true {
      presses.forEach { press in
        (press as? Press)?.clear()
        view.removeGestureRecognizer(press)
      }
    } else if presses.isEmpty {
      let press = Press(target: self, action: #selector(pressed))
      press.ident = ident
      press.state_ = { [weak self] value in self?.updateNodeState(ident, flag: 1 << 0, on: (value & 1) != 0) }
      view.addGestureRecognizer(press)
      view.isUserInteractionEnabled = true
    }

    if let accessible = read("accessible") as? Bool { view.isAccessibilityElement = accessible }
    if let label = read("accessibilityLabel") as? String {
      view.accessibilityLabel = label
      if view.isAccessibilityElement == false && props["accessible"] == nil { view.isAccessibilityElement = true }
    } else if props.keys.contains("accessibilityLabel") {
      view.accessibilityLabel = nil
    }
    if let hint = read("accessibilityHint") as? String {
      view.accessibilityHint = hint
    } else if props.keys.contains("accessibilityHint") {
      view.accessibilityHint = nil
    }
    let hidden = read("accessibilityElementsHidden") as? Bool ?? false
    let importance = read("importantForAccessibility") as? String
    view.accessibilityElementsHidden = hidden || importance == "no-hide-descendants"
    _ = read("accessibilityLiveRegion")

    var combinedTraits = traits(for: read("accessibilityRole") as? String)
    if isDisabled { combinedTraits.insert(.notEnabled) }
    if a11yState?["selected"] as? Bool == true { combinedTraits.insert(.selected) }
    if !combinedTraits.isEmpty { view.accessibilityTraits = combinedTraits }

    if let a11yValue = read("accessibilityValue") as? [String: Any] {
      if let text = a11yValue["text"] as? String {
        view.accessibilityValue = text
      } else if let now = a11yValue["now"] {
        view.accessibilityValue = "\(now)"
      }
    }

    for key in props["unhandled"] as? [String] ?? [] where !seen.contains(key) {
      NSLog("rcx: ignored key on %@: %@", String(describing: type(of: view)), key)
    }
  }

  func textViewDidChange(_ textView: UITextView) {
    let ident = Int32(textView.tag)
    let data = try! JSONSerialization.data(withJSONObject: textView.text ?? "", options: .fragmentsAllowed)
    bridge.event(ident, name: "change", json: String(decoding: data, as: UTF8.self))
  }

  func scrollViewDidScroll(_ scroll: UIScrollView) {
    let ident = Int32(scroll.tag)
    guard scrollers.contains(ident) else { return }
    bridge.event(ident, name: "scroll", json: "{\"x\":\(scroll.contentOffset.x),\"y\":\(scroll.contentOffset.y),\"width\":\(scroll.bounds.width),\"height\":\(scroll.bounds.height)}")
  }

  func webView(_ webView: WKWebView, didFinish navigation: WKNavigation!) {
    let ident = Int32(webView.tag)
    let url = webView.url?.absoluteString ?? ""
    if let data = try? JSONSerialization.data(withJSONObject: url, options: .fragmentsAllowed) {
      bridge.event(ident, name: "load", json: String(decoding: data, as: UTF8.self))
    }
  }

  private func load(_ ident: Int32, into picture: Picture, source: String) {
    if sources[ident] == source { return }
    sources[ident] = source
    let cached = images.object(forKey: source as NSString)
    picture.show(cached)
    guard cached == nil, let url = URL(string: source) else { return }
    URLSession.shared.dataTask(with: url) { [weak self, weak picture] data, _, _ in
      guard let data, let image = UIImage(data: data) else { return }
      DispatchQueue.main.async {
        self?.images.setObject(image, forKey: source as NSString)
        if self?.sources[ident] == source { picture?.show(image) }
      }
    }.resume()
  }

  @objc private func pressed(_ press: Press) {
    if disabled.contains(press.ident) { return }
    bridge.event(press.ident, name: "press", json: "null")
  }

  func insert(_ parent: Int32, child: Int32, index: Int32) {
    guard let owner = views[parent], let view = views[child] else { return }
    view.removeFromSuperview()
    let offset = owner.subviews.contains { $0.tag == BlurView.backdrop } ? 1 : 0
    owner.insertSubview(view, at: Int(index) + offset)
  }

  func remove(_ ident: Int32) {
    effects[ident] = nil
    views.removeValue(forKey: ident)?.removeFromSuperview()
    scrollers.remove(ident)
    disabled.remove(ident)
    sources.removeValue(forKey: ident)
  }

  func frame(_ ident: Int32, rect: CGRect, contentSize: CGSize) {
    guard let view = views[ident] else { return }
    let resized = view.frame.size != rect.size
    view.transform = .identity
    view.frame = rect
    effects[ident]?.apply(to: view)
    if let scroll = view as? UIScrollView {
      scroll.contentSize = CGSize(width: max(rect.width, contentSize.width), height: max(rect.height, contentSize.height))
      // Deferred so that on first layout the event is queued after background.js has been scheduled.
      if resized {
        DispatchQueue.main.async { [weak self] in self?.scrollViewDidScroll(scroll) }
      }
    }
  }

  func measure(_ ident: Int32, maxWidth: CGFloat) -> CGSize {
    guard let view = views[ident] else { return .zero }
    let size = view.sizeThatFits(CGSize(width: maxWidth, height: .greatestFiniteMagnitude))
    return CGSize(width: ceil(size.width), height: ceil(size.height))
  }
}

final class Press: UITapGestureRecognizer {
  var ident: Int32 = 0
  var state_: ((UInt8) -> Void)?

  override func reset() {
    super.reset()
    state_?(0)
  }
  private var shade: CALayer?

  override func touchesBegan(_ touches: Set<UITouch>, with event: UIEvent) {
    super.touchesBegan(touches, with: event)
    state_?(1)
  }

  override func touchesEnded(_ touches: Set<UITouch>, with event: UIEvent) {
    super.touchesEnded(touches, with: event)
    state_?(0)
  }

  override func touchesCancelled(_ touches: Set<UITouch>, with event: UIEvent) {
    super.touchesCancelled(touches, with: event)
    state_?(0)
  }

  func clear() {
    shade?.removeFromSuperlayer()
    shade = nil
  }

  override func touchesBegan(_ touches: Set<UITouch>, with event: UIEvent) {
    super.touchesBegan(touches, with: event)
    guard let view, shade == nil else { return }
    let layer = CALayer()
    layer.frame = view.bounds
    layer.cornerRadius = view.layer.cornerRadius
    layer.backgroundColor = UIColor.black.withAlphaComponent(0.2).cgColor
    layer.zPosition = 1
    view.layer.addSublayer(layer)
    shade = layer
  }

  override func touchesMoved(_ touches: Set<UITouch>, with event: UIEvent) {
    super.touchesMoved(touches, with: event)
    if state == .failed { clear() }
  }

  override func touchesEnded(_ touches: Set<UITouch>, with event: UIEvent) {
    super.touchesEnded(touches, with: event)
    clear()
  }

  override func touchesCancelled(_ touches: Set<UITouch>, with event: UIEvent) {
    super.touchesCancelled(touches, with: event)
    clear()
  }

  override func reset() {
    super.reset()
    clear()
  }
}

final class Picture: UIView {
  func show(_ image: UIImage?) {
    guard let image, image.imageOrientation != .up else {
      layer.contents = image?.cgImage
      return
    }
    layer.contents = UIGraphicsImageRenderer(size: image.size).image { _ in image.draw(at: .zero) }.cgImage
  }
}

final class BlurView: UIVisualEffectView {
  static let content = 7001
  static let backdrop = 7002
  private var animator: UIViewPropertyAnimator?

  var amount: CGFloat = 0 {
    didSet {
      animator?.stopAnimation(true)
      effect = nil
      animator = UIViewPropertyAnimator(duration: 1, curve: .linear) { [weak self] in self?.effect = UIBlurEffect(style: .regular) }
      animator?.pausesOnCompletion = true
      animator?.fractionComplete = amount
    }
  }

  deinit { animator?.stopAnimation(true) }
}

struct Effects {
  let transform: String
  let clip: String
  let mask: String
  let origin: String
  let shadow: String
  let image: String
  let filter: String
  let backdrop: String
  let props: [String: Any]

  func apply(to view: UIView) {
    let size = view.bounds.size
    blur(view, filter, BlurView.content)
    if !(view is UILabel) { blur(view, backdrop, BlurView.backdrop) }
    var result = CATransform3DIdentity
    for (name, body) in calls(transform) {
      let args = body.split(whereSeparator: { $0 == "," || $0 == " " }).map(String.init)
      guard let first = args.first else { continue }
      var step = CGAffineTransform.identity
      if name == "perspective" || name == "rotatex" || name == "rotatey" {
        var tilt = CATransform3DIdentity
        if name == "perspective" {
          tilt.m34 = -1 / max(1, length(first, size.width))
        } else {
          tilt = CATransform3DMakeRotation(degrees(first) * .pi / 180, name == "rotatex" ? 1 : 0, name == "rotatey" ? 1 : 0, 0)
        }
        result = CATransform3DConcat(tilt, result)
        continue
      }
      switch name {
      case "translate":
        step = CGAffineTransform(translationX: length(first, size.width), y: args.count > 1 ? length(args[1], size.height) : 0)
      case "translatex": step = CGAffineTransform(translationX: length(first, size.width), y: 0)
      case "translatey": step = CGAffineTransform(translationX: 0, y: length(first, size.height))
      case "rotate": step = CGAffineTransform(rotationAngle: degrees(first) * .pi / 180)
      case "scale": step = CGAffineTransform(scaleX: number(first), y: number(args.count > 1 ? args[1] : first))
      case "scalex": step = CGAffineTransform(scaleX: number(first), y: 1)
      case "scaley": step = CGAffineTransform(scaleX: 1, y: number(first))
      case "skew":
        step = CGAffineTransform(a: 1, b: args.count > 1 ? tan(degrees(args[1]) * .pi / 180) : 0, c: tan(degrees(first) * .pi / 180), d: 1, tx: 0, ty: 0)
      case "skewx": step = CGAffineTransform(a: 1, b: 0, c: tan(degrees(first) * .pi / 180), d: 1, tx: 0, ty: 0)
      case "skewy": step = CGAffineTransform(a: 1, b: tan(degrees(first) * .pi / 180), c: 0, d: 1, tx: 0, ty: 0)
      case "matrix" where args.count == 6:
        step = CGAffineTransform(a: number(args[0]), b: number(args[1]), c: number(args[2]), d: number(args[3]), tx: number(args[4]), ty: number(args[5]))
      default: break
      }
      result = CATransform3DConcat(CATransform3DMakeAffineTransform(step), result)
    }
    let pivot = origin.split(separator: " ").map(String.init)
    let dx = pivot.count > 0 ? position(pivot[0], size.width) - size.width / 2 : 0
    let dy = pivot.count > 1 ? position(pivot[1], size.height) - size.height / 2 : 0
    view.layer.transform = CATransform3DConcat(CATransform3DConcat(CATransform3DMakeTranslation(-dx, -dy, 0), result), CATransform3DMakeTranslation(dx, dy, 0))
    paint(view, size)
    let shape = shapeLayer(size)
    if let gradient = gradientLayer(size) {
      gradient.mask = shape
      view.layer.mask = gradient
    } else {
      view.layer.mask = shape
    }
  }

  private func blur(_ view: UIView, _ value: String, _ tag: Int) {
    let radius = calls(value).first { $0.0 == "blur" }.map { number($0.1) } ?? 0
    var current = view.subviews.compactMap { $0 as? BlurView }.first { $0.tag == tag }
    if radius <= 0 {
      current?.removeFromSuperview()
      return
    }
    if current == nil {
      let made = BlurView(effect: nil)
      made.tag = tag
      made.frame = view.bounds
      made.autoresizingMask = [.flexibleWidth, .flexibleHeight]
      made.isUserInteractionEnabled = false
      if tag == BlurView.backdrop { view.insertSubview(made, at: 0) } else { view.addSubview(made) }
      current = made
    }
    current?.amount = min(1, radius / 30)
    current?.layer.cornerRadius = view.layer.cornerRadius
    current?.clipsToBounds = true
  }

  private func path(_ body: String) -> UIBezierPath {
    let tokens = body.split(separator: " ").map(String.init)
    let result = UIBezierPath()
    var i = 1
    let point = { () -> CGPoint in
      let next = CGPoint(x: Double(tokens[i]) ?? 0, y: Double(tokens[i + 1]) ?? 0)
      i += 2
      return next
    }
    while i < tokens.count {
      let name = tokens[i]
      i += 1
      if name == "M" { result.move(to: point()) }
      else if name == "L" { result.addLine(to: point()) }
      else if name == "C" {
        let first = point()
        let second = point()
        result.addCurve(to: point(), controlPoint1: first, controlPoint2: second)
      } else if name == "Z" { result.close() }
    }
    return result
  }

  private func shapeLayer(_ size: CGSize) -> CAShapeLayer? {
    guard let first = calls(clip).first else { return nil }
    let (name, body) = first
    let w = size.width
    let h = size.height
    let path: UIBezierPath
    if name == "path" {
      path = self.path(body)
    } else if name == "ellipse" {
      let parts = " \(body) ".components(separatedBy: " at ")
      let radii = parts[0].split(separator: " ").map(String.init)
      let at = parts.count > 1 ? parts[1].split(separator: " ").map(String.init) : ["50%", "50%"]
      guard let first = radii.first, let x = at.first else { return nil }
      let rx = length(first, w)
      let ry = length(radii.last ?? first, h)
      path = UIBezierPath(ovalIn: CGRect(x: position(x, w) - rx, y: position(at.last ?? x, h) - ry, width: rx * 2, height: ry * 2))
    } else if name == "circle" {
      let parts = " \(body) ".components(separatedBy: " at ")
      let radius = parts[0].trimmingCharacters(in: .whitespaces)
      let r = radius.isEmpty ? min(w, h) / 2 : length(radius, hypot(w, h) / sqrt(2))
      let at = parts.count > 1 ? parts[1].split(separator: " ").map(String.init) : []
      let center = CGPoint(x: at.count > 0 ? position(at[0], w) : w / 2, y: at.count > 1 ? position(at[1], h) : h / 2)
      path = UIBezierPath(arcCenter: center, radius: r, startAngle: 0, endAngle: .pi * 2, clockwise: true)
    } else if name == "inset" {
      let parts = body.components(separatedBy: " round ")
      let edges = parts[0].split(separator: " ").map(String.init)
      guard let top = edges.first else { return nil }
      let right = edges.count > 1 ? edges[1] : top
      let bottom = edges.count > 2 ? edges[2] : top
      let left = edges.count > 3 ? edges[3] : right
      let x = length(left, w)
      let y = length(top, h)
      let rect = CGRect(x: x, y: y, width: max(0, w - x - length(right, w)), height: max(0, h - y - length(bottom, h)))
      let round = parts.count > 1 ? parts[1].split(separator: " ").first.map(String.init) ?? "0" : "0"
      path = UIBezierPath(roundedRect: rect, cornerRadius: length(round, w))
    } else if name == "polygon" {
      path = UIBezierPath()
      for point in body.split(separator: ",") {
        let at = point.split(separator: " ").map(String.init)
        if at.count < 2 { continue }
        let next = CGPoint(x: length(at[0], w), y: length(at[1], h))
        if path.isEmpty { path.move(to: next) } else { path.addLine(to: next) }
      }
      path.close()
    } else {
      return nil
    }
    let layer = CAShapeLayer()
    layer.path = path.cgPath
    if name == "path" && body.hasPrefix("evenodd") { layer.fillRule = .evenOdd }
    return layer
  }

  private func value(_ key: String) -> CGFloat? {
    (props[key] as? NSNumber).map { CGFloat(truncating: $0) }
  }

  private func color(_ hex: String) -> UIColor {
    if !hex.hasPrefix("#") { return .clear }
    var full = String(hex.dropFirst())
    if full.count < 5 { full = full.map { "\($0)\($0)" }.joined() }
    if full.count == 6 { full += "ff" }
    let rgba = UInt32(full, radix: 16) ?? 0
    let part = { (shift: UInt32) in CGFloat((rgba >> shift) & 255) / 255 }
    return UIColor(red: part(24), green: part(16), blue: part(8), alpha: part(0))
  }

  private func paint(_ view: UIView, _ size: CGSize) {
    let words = shadow.split(separator: " ").map(String.init)
    if words.count >= 2 && !shadow.hasPrefix("inset") {
      var ink = UIColor(white: 0, alpha: 0.4)
      if let open = shadow.range(of: "rgba(") {
        let c = shadow[open.upperBound...].dropLast().split(separator: ",").map { number(String($0)) }
        if c.count == 4 { ink = UIColor(red: c[0] / 255, green: c[1] / 255, blue: c[2] / 255, alpha: c[3]) }
      } else if let hex = words.first(where: { $0.hasPrefix("#") }) {
        ink = color(hex)
      }
      view.layer.shadowColor = ink.cgColor
      view.layer.shadowOpacity = 1
      view.layer.shadowOffset = CGSize(width: number(words[0]), height: number(words[1]))
      view.layer.shadowRadius = words.count > 2 ? number(words[2]) / 2 : 0
    } else {
      view.layer.shadowOpacity = 0
    }

    if type(of: view) != UIView.self || size.width <= 0 || size.height <= 0 { return }
    let sides = ["Top", "Right", "Bottom", "Left"]
    let corners = ["TopLeft", "TopRight", "BottomRight", "BottomLeft"]
    let custom = !image.isEmpty || sides.contains { props["border\($0)Width"] != nil } || corners.contains { props["border\($0)Radius"] != nil }
    if !custom {
      view.layer.contents = nil
      return
    }
    let radius = value("borderRadius") ?? 0
    let r = corners.map { value("border\($0)Radius") ?? radius }
    let widths = sides.map { value("border\($0)Width") ?? value("borderWidth") ?? 0 }
    let inks = sides.map { color(props["border\($0)Color"] as? String ?? props["borderColor"] as? String ?? "#000000ff") }
    let w = size.width
    let h = size.height
    let picture = UIGraphicsImageRenderer(size: size).image { renderer in
      let context = renderer.cgContext
      let outer = rounded(CGRect(origin: .zero, size: size), r)
      context.saveGState()
      outer.addClip()
      color(props["backgroundColor"] as? String ?? "").setFill()
      outer.fill()
      drawGradient(context, size)
      context.restoreGState()
      let inside = CGRect(x: widths[3], y: widths[0], width: max(0, w - widths[3] - widths[1]), height: max(0, h - widths[0] - widths[2]))
      let ring = rounded(CGRect(origin: .zero, size: size), r)
      ring.append(rounded(inside, r.map { max(0, $0 - widths[0]) }))
      ring.usesEvenOddFillRule = true
      let a = CGPoint(x: inside.minX, y: inside.minY)
      let b = CGPoint(x: inside.maxX, y: inside.minY)
      let c = CGPoint(x: inside.maxX, y: inside.maxY)
      let d = CGPoint(x: inside.minX, y: inside.maxY)
      let wedges = [
        [CGPoint(x: 0, y: 0), CGPoint(x: w, y: 0), b, a],
        [CGPoint(x: w, y: 0), CGPoint(x: w, y: h), c, b],
        [CGPoint(x: w, y: h), CGPoint(x: 0, y: h), d, c],
        [CGPoint(x: 0, y: h), CGPoint(x: 0, y: 0), a, d]
      ]
      for (index, points) in wedges.enumerated() where widths[index] > 0 {
        context.saveGState()
        context.addLines(between: points)
        context.closePath()
        context.clip()
        inks[index].setFill()
        ring.fill()
        context.restoreGState()
      }
    }
    view.backgroundColor = nil
    view.layer.borderWidth = 0
    view.layer.cornerRadius = 0
    view.layer.contents = picture.cgImage
  }

  private func rounded(_ rect: CGRect, _ r: [CGFloat]) -> UIBezierPath {
    let path = UIBezierPath()
    path.move(to: CGPoint(x: rect.minX + r[0], y: rect.minY))
    path.addArc(withCenter: CGPoint(x: rect.maxX - r[1], y: rect.minY + r[1]), radius: r[1], startAngle: -.pi / 2, endAngle: 0, clockwise: true)
    path.addArc(withCenter: CGPoint(x: rect.maxX - r[2], y: rect.maxY - r[2]), radius: r[2], startAngle: 0, endAngle: .pi / 2, clockwise: true)
    path.addArc(withCenter: CGPoint(x: rect.minX + r[3], y: rect.maxY - r[3]), radius: r[3], startAngle: .pi / 2, endAngle: .pi, clockwise: true)
    path.addArc(withCenter: CGPoint(x: rect.minX + r[0], y: rect.minY + r[0]), radius: r[0], startAngle: .pi, endAngle: .pi * 1.5, clockwise: true)
    path.close()
    return path
  }

  private func drawGradient(_ context: CGContext, _ size: CGSize) {
    let radial = image.hasPrefix("radial-gradient(")
    if !radial && !image.hasPrefix("linear-gradient(") { return }
    var parts = image.dropFirst(16).dropLast().split(separator: ",").map { $0.trimmingCharacters(in: .whitespaces) }
    var angle: CGFloat = 180
    var center = CGPoint(x: size.width / 2, y: size.height / 2)
    if radial, let head = parts.first, head.contains("at ") {
      let point = (head.components(separatedBy: "at ").last ?? "").split(separator: " ").map(String.init)
      if let x = point.first { center.x = position(x, size.width) }
      if point.count > 1 { center.y = position(point[1], size.height) }
    }
    if let head = parts.first, !head.hasPrefix("#"), !head.hasPrefix("transparent") {
      if head.hasSuffix("deg") { angle = number(head) }
      if head == "to top" { angle = 0 }
      if head == "to right" { angle = 90 }
      if head == "to left" { angle = 270 }
      parts.removeFirst()
    }
    let inks = parts.map { color($0.split(separator: " ").first.map(String.init) ?? "").cgColor }
    let stops: [CGFloat] = parts.enumerated().map { item in
      let words = item.element.split(separator: " ").map(String.init)
      return words.count > 1 && words[1].hasSuffix("%") ? number(words[1]) / 100 : CGFloat(item.offset) / CGFloat(max(1, parts.count - 1))
    }
    guard inks.count > 1, let gradient = CGGradient(colorsSpace: CGColorSpaceCreateDeviceRGB(), colors: inks as CFArray, locations: stops) else { return }
    if radial {
      context.drawRadialGradient(gradient, startCenter: center, startRadius: 0, endCenter: center, endRadius: hypot(size.width, size.height) / 2, options: .drawsAfterEndLocation)
      return
    }
    let dx = sin(angle * .pi / 180)
    let dy = -cos(angle * .pi / 180)
    let half = (abs(size.width * dx) + abs(size.height * dy)) / 2
    context.drawLinearGradient(gradient, start: CGPoint(x: center.x - dx * half, y: center.y - dy * half), end: CGPoint(x: center.x + dx * half, y: center.y + dy * half), options: [.drawsBeforeStartLocation, .drawsAfterEndLocation])
  }

  private func gradientLayer(_ size: CGSize) -> CAGradientLayer? {
    let prefix = "linear-gradient("
    if !mask.hasPrefix(prefix) || size.width <= 0 || size.height <= 0 { return nil }
    var parts = mask.dropFirst(prefix.count).dropLast().split(separator: ",").map { $0.trimmingCharacters(in: .whitespaces) }
    guard let head = parts.first else { return nil }
    var angle: CGFloat = 180
    if head.hasPrefix("to ") {
      angle = head == "to top" ? 0 : head == "to right" ? 90 : head == "to left" ? 270 : 180
      parts.removeFirst()
    } else if head.hasSuffix("deg") || head.hasSuffix("turn") || head.hasSuffix("rad") {
      angle = degrees(head)
      parts.removeFirst()
    }
    if parts.count < 2 { return nil }
    var colors: [CGColor] = []
    var stops: [NSNumber] = []
    for (index, part) in parts.enumerated() {
      let stop = part.split(separator: " ").map(String.init)
      colors.append(UIColor(white: 0, alpha: alpha(stop[0])).cgColor)
      let even = CGFloat(index) / CGFloat(parts.count - 1)
      let value = stop.count > 1 && stop[1].hasSuffix("%") ? number(stop[1]) / 100 : even
      stops.append(NSNumber(value: Double(value)))
    }
    let dx = sin(angle * .pi / 180)
    let dy = -cos(angle * .pi / 180)
    let half = (abs(size.width * dx) + abs(size.height * dy)) / 2
    let layer = CAGradientLayer()
    layer.frame = CGRect(origin: .zero, size: size)
    layer.colors = colors
    layer.locations = stops
    layer.startPoint = CGPoint(x: 0.5 - dx * half / size.width, y: 0.5 - dy * half / size.height)
    layer.endPoint = CGPoint(x: 0.5 + dx * half / size.width, y: 0.5 + dy * half / size.height)
    return layer
  }

  private func alpha(_ color: String) -> CGFloat {
    if color == "transparent" { return 0 }
    if color.hasPrefix("#") && color.count == 5 { return CGFloat(Int(color.suffix(1), radix: 16) ?? 15) / 15 }
    if color.hasPrefix("#") && color.count == 9 { return CGFloat(Int(color.suffix(2), radix: 16) ?? 255) / 255 }
    return 1
  }

  private func calls(_ text: String) -> [(String, String)] {
    text.split(separator: ")").compactMap { piece in
      guard let open = piece.firstIndex(of: "(") else { return nil }
      let name = piece[..<open].trimmingCharacters(in: .whitespaces).lowercased()
      return (name, String(piece[piece.index(after: open)...]))
    }
  }

  private func number(_ text: String) -> CGFloat {
    CGFloat(Double(text.trimmingCharacters(in: CharacterSet.letters.union(CharacterSet(charactersIn: "% ")))) ?? 0)
  }

  private func degrees(_ text: String) -> CGFloat {
    if text.hasSuffix("turn") { return number(text) * 360 }
    if text.hasSuffix("rad") && !text.hasSuffix("grad") { return number(text) * 180 / .pi }
    return number(text)
  }

  private func length(_ text: String, _ total: CGFloat) -> CGFloat {
    text.hasSuffix("%") ? total * number(text) / 100 : number(text)
  }

  private func position(_ text: String, _ total: CGFloat) -> CGFloat {
    if text == "center" { return total / 2 }
    if text == "left" || text == "top" { return 0 }
    if text == "right" || text == "bottom" { return total }
    return length(text, total)
  }
}
