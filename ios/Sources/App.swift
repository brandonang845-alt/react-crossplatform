import UIKit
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
    if started { return bridge.resize(root.bounds.size) }
    started = true
    views[0] = root
    _ = modules
    bridge.start(bundle("main"), background: bundle("background"), size: root.bounds.size)
  }

  private func bundle(_ name: String) -> String {
    let url = Bundle.main.url(forResource: name, withExtension: "js")!
    return try! String(contentsOf: url, encoding: .utf8)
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
      made = field
    case "switch":
      let toggle = UISwitch()
      toggle.addAction(UIAction { [weak self, weak toggle] _ in
        self?.bridge.event(ident, name: "change", json: String(toggle?.isOn ?? false))
      }, for: .valueChanged)
      made = toggle
    case "checkbox":
      let box = UIButton(type: .system)
      box.setImage(UIImage(systemName: "square"), for: .normal)
      box.setImage(UIImage(systemName: "checkmark.square.fill"), for: .selected)
      box.addAction(UIAction { [weak self, weak box] _ in
        self?.bridge.event(ident, name: "change", json: String(!(box?.isSelected ?? false)))
      }, for: .touchUpInside)
      made = box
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

    let a11yState = read("accessibilityState") as? [String: Any]
    let isDisabled = (read("disabled") as? Bool == true) || (a11yState?["disabled"] as? Bool == true)
    if isDisabled { disabled.insert(ident) } else { disabled.remove(ident) }
    if let control = view as? UIControl { control.isEnabled = !isDisabled }

    let font = UIFont.systemFont(ofSize: number("fontSize") ?? 16, weight: (number("fontWeight") ?? 400) >= 600 ? .semibold : .regular)
    let ink = color(read("color")) ?? .black
    let align = read("textAlign") as? String
    let alignment: NSTextAlignment = align == "center" ? .center : align == "right" ? .right : .natural
    if let label = view as? UILabel {
      if let runs = read("runs") as? [[String: Any]], !runs.isEmpty {
        let attributed = NSMutableAttributedString()
        for run in runs {
          let piece = run["text"] as? String ?? ""
          let runFont = UIFont.systemFont(
            ofSize: (run["fontSize"] as? NSNumber).map { CGFloat(truncating: $0) } ?? (number("fontSize") ?? 16),
            weight: ((run["fontWeight"] as? NSNumber).map { CGFloat(truncating: $0) } ?? (number("fontWeight") ?? 400)) >= 600 ? .semibold : .regular
          )
          let runColor = color(run["color"]) ?? ink
          attributed.append(NSAttributedString(string: piece, attributes: [.font: runFont, .foregroundColor: runColor]))
        }
        label.attributedText = attributed
      } else {
        label.text = read("text") as? String
        label.font = font
        label.textColor = ink
      }
      label.textAlignment = alignment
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
    let checked = read("checked") as? Bool ?? false
    (view as? UISwitch)?.isOn = checked
    if !(view is UISwitch) { (view as? UIButton)?.isSelected = checked }
    let presses = view.gestureRecognizers?.filter { $0 is Press } ?? []
    if read("pressable") as? Bool != true {
      presses.forEach { press in
        (press as? Press)?.clear()
        view.removeGestureRecognizer(press)
      }
    } else if presses.isEmpty {
      let press = Press(target: self, action: #selector(pressed))
      press.ident = ident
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
    owner.insertSubview(view, at: Int(index))
  }

  func remove(_ ident: Int32) {
    views.removeValue(forKey: ident)?.removeFromSuperview()
    scrollers.remove(ident)
    disabled.remove(ident)
    sources.removeValue(forKey: ident)
  }

  func frame(_ ident: Int32, rect: CGRect, contentSize: CGSize) {
    guard let view = views[ident] else { return }
    let resized = view.frame.size != rect.size
    view.frame = rect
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
  private var shade: CALayer?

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
