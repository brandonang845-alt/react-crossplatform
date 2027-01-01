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
  private var fontCache: [String: UIFont] = [:]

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

  override var preferredStatusBarStyle: UIStatusBarStyle { traitCollection.userInterfaceStyle == .dark ? .lightContent : .darkContent }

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
    setNeedsStatusBarAppearanceUpdate()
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
    guard let url = Bundle.main.url(forResource: name, withExtension: "js"),
          let content = try? String(contentsOf: url, encoding: .utf8) else {
      unsupported("missing bundle resource: \(name).js")
      return ""
    }
    return content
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
      let scheme = url.scheme?.lowercased() ?? ""
      if ["http", "https", "mailto", "tel", "sms"].contains(scheme) {
        DispatchQueue.main.async { UIApplication.shared.open(url) }
      } else {
        unsupported("blocked unsupported URL scheme: \(scheme)")
      }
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
      let label = Label()
      label.numberOfLines = 0
      made = label
    case "textbox":
      let field = Field()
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
    guard let text = value as? String else { return nil }
    return parseColor(text)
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
    view.layer.zPosition = (number("zIndex") ?? 0) + (number("order") ?? 0) * 0.001
    let one = { (key: String, fallback: String, accepted: [String]) -> String in
      let value = read(key) as? String ?? fallback
      if value.isEmpty || value == fallback { return fallback }
      if accepted.contains(value) { return value }
      unsupported("unsupported value \(key): \(value)")
      return fallback
    }
    let display = one("display", "flex", ["block", "grid", "none"])
    let visibility = one("visibility", "visible", ["hidden"])
    _ = one("overflow", "visible", ["hidden", "scroll"])
    view.isHidden = display == "none" || visibility == "hidden"
    let rtl = one("direction", "ltr", ["rtl"]) == "rtl"
    view.semanticContentAttribute = rtl ? .forceRightToLeft : .forceLeftToRight
    let blend = read("mixBlendMode") as? String ?? "normal"
    let blends = ["multiply", "screen", "overlay", "darken", "lighten", "color-dodge", "color-burn", "hard-light", "soft-light", "difference", "exclusion", "hue", "saturation", "color", "luminosity"]
    if blends.contains(blend) {
      let parts = blend.split(separator: "-")
      view.layer.compositingFilter = String(parts[0]) + parts.dropFirst().map { $0.capitalized }.joined() + "BlendMode"
    } else {
      view.layer.compositingFilter = nil
      if blend != "normal" { unsupported("unsupported value mixBlendMode: \(blend)") }
    }
    view.layer.sublayers?.filter { $0.name == "rcx-outline" }.forEach { $0.removeFromSuperlayer() }
    let outlineStyle = read("outlineStyle") as? String ?? "none"
    let outlineWidth = number("outlineWidth") ?? 3
    let outlineOffset = number("outlineOffset") ?? 0
    let outlineColor = color(read("outlineColor")) ?? .black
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
      read: read)
    effects[ident] = effect
    effect.apply(to: view)

    let a11yState = read("accessibilityState") as? [String: Any]
    let isDisabled = (read("disabled") as? Bool == true) || (a11yState?["disabled"] as? Bool == true)
    if isDisabled { disabled.insert(ident) } else { disabled.remove(ident) }
    if let control = view as? UIControl { control.isEnabled = !isDisabled }

    let family = (read("fontFamily") as? String ?? "").split(separator: ",").first.map { $0.trimmingCharacters(in: CharacterSet(charactersIn: " \"'")) } ?? ""
    let face = { [self] (size: CGFloat, weight: UIFont.Weight) -> UIFont in
      let key = "\(family)|\(size)|\(weight.rawValue)"
      if let cached = fontCache[key] { return cached }
      let system = UIFont.systemFont(ofSize: size, weight: weight)
      let resolved: UIFont
      if family == "monospace" { resolved = UIFont.monospacedSystemFont(ofSize: size, weight: weight) }
      else if family == "serif", let serif = system.fontDescriptor.withDesign(.serif) { resolved = UIFont(descriptor: serif, size: size) }
      else { resolved = UIFont(name: family, size: size) ?? system }
      fontCache[key] = resolved
      return resolved
    }
    let weigh = { (value: CGFloat) -> UIFont.Weight in
      let steps: [UIFont.Weight] = [.ultraLight, .thin, .light, .regular, .medium, .semibold, .bold, .heavy, .black]
      return steps[max(0, min(8, Int((value / 100).rounded()) - 1))]
    }
    let font = face(number("fontSize") ?? 16, weigh(number("fontWeight") ?? 400))
    let ink = color(read("color")) ?? .black
    let align = one("textAlign", "start", ["left", "center", "right", "end"])
    _ = one("fontStyle", "normal", ["italic"])
    let alignment: NSTextAlignment = align == "center" ? .center : align == "right" || (align == "end" && !rtl) ? .right : align == "left" || align == "end" ? .left : .natural
    if let label = view as? UILabel {
      if let runs = read("runs") as? [[String: Any]], !runs.isEmpty {
        let attributed = NSMutableAttributedString()
        for run in runs {
          let piece = run["text"] as? String ?? ""
          let runFont = face(
            (run["fontSize"] as? NSNumber).map { CGFloat(truncating: $0) } ?? (number("fontSize") ?? 16),
            weigh((run["fontWeight"] as? NSNumber).map { CGFloat(truncating: $0) } ?? (number("fontWeight") ?? 400))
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
    let inset = { (side: String) -> CGFloat in
      (number("padding" + side) ?? number("padding") ?? 0) + (number("border" + side + "Width") ?? number("borderWidth") ?? 0)
    }
    let insets = UIEdgeInsets(top: inset("Top"), left: inset("Left"), bottom: inset("Bottom"), right: inset("Right"))
    if let label = view as? Label {
      label.insets = insets
      label.setNeedsDisplay()
    }
    if let label = view as? UILabel {
      let space = one("whiteSpace", "normal", ["nowrap", "pre-wrap"])
      let overflow = one("textOverflow", "clip", ["ellipsis"])
      label.numberOfLines = space == "nowrap" ? 1 : 0
      label.lineBreakMode = space != "nowrap" ? .byWordWrapping : overflow == "ellipsis" ? .byTruncatingTail : .byClipping
      let spacing = number("wordSpacing") ?? 0
      let indent = number("textIndent") ?? 0
      let shadow = read("textShadow") as? String ?? "none"
      let styled = NSMutableAttributedString(attributedString: label.attributedText ?? NSAttributedString(string: ""))
      let whole = NSRange(location: 0, length: styled.length)
      if styled.length > 0 {
        let existing = styled.attribute(.paragraphStyle, at: 0, effectiveRange: nil) as? NSParagraphStyle
        let paragraph = (existing?.mutableCopy() as? NSMutableParagraphStyle) ?? NSMutableParagraphStyle()
        paragraph.alignment = alignment
        paragraph.firstLineHeadIndent = indent
        paragraph.lineBreakMode = label.lineBreakMode
        paragraph.baseWritingDirection = rtl ? .rightToLeft : .leftToRight
        styled.addAttribute(.paragraphStyle, value: paragraph, range: whole)
        if spacing != 0 {
          let characters = styled.string as NSString
          for index in 0..<characters.length where characters.character(at: index) == 32 {
            let kern = (styled.attribute(.kern, at: index, effectiveRange: nil) as? CGFloat) ?? 0
            styled.addAttribute(.kern, value: kern + spacing, range: NSRange(location: index, length: 1))
          }
        }
        if shadow != "none" && !shadow.isEmpty {
          var rest = shadow
          var tint = UIColor.black
          if let open = rest.range(of: "rgba("), let close = rest.range(of: ")", range: open.upperBound..<rest.endIndex) {
            let c = rest[open.upperBound..<close.lowerBound].split(separator: ",").compactMap { Double($0.trimmingCharacters(in: .whitespaces)) }
            if c.count == 4 { tint = UIColor(red: c[0] / 255, green: c[1] / 255, blue: c[2] / 255, alpha: c[3]) }
            rest.removeSubrange(open.lowerBound..<close.upperBound)
          }
          var sizes: [CGFloat] = []
          for word in rest.split(separator: " ").map(String.init) {
            if word.hasPrefix("#") { tint = color(word) ?? tint }
            else if let size = Double(word.replacingOccurrences(of: "px", with: "")) { sizes.append(CGFloat(size)) }
            else { unsupported("unsupported value textShadow: \(word)") }
          }
          if sizes.count >= 2 {
            let drop = NSShadow()
            drop.shadowOffset = CGSize(width: sizes[0], height: sizes[1])
            drop.shadowBlurRadius = sizes.count > 2 ? sizes[2] : 0
            drop.shadowColor = tint
            styled.addAttribute(.shadow, value: drop, range: whole)
          }
        }
        label.attributedText = styled
      }
    }
    let wantsMultiline = read("multiline") as? Bool == true
    if wantsMultiline, view is UITextField {
      let area = TextArea(frame: view.frame)
      area.tag = Int(ident)
      area.delegate = self
      if let parent = view.superview, let idx = parent.subviews.firstIndex(of: view) {
        view.removeFromSuperview()
        parent.insertSubview(area, at: idx)
      }
      views[ident] = area
      return update(ident, props: json)
    } else if !wantsMultiline, view is UITextView {
      let field = Field(frame: view.frame)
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
      if let padded = field as? Field {
        padded.insets = insets
        padded.setNeedsLayout()
      }
    }
    if let area = views[ident] as? UITextView {
      let next = read("value") as? String ?? ""
      if area.text != next { area.text = next }
      area.font = font
      area.textContainerInset = insets
      area.textContainer.lineFragmentPadding = 0
      area.textColor = ink
      area.textAlignment = alignment
      area.isEditable = !isDisabled
      if let textArea = area as? TextArea {
        textArea.placeholder = read("placeholder") as? String
        textArea.syncPlaceholder()
      }
    }
    if read("scrollable") as? Bool == true { scrollers.insert(ident) }
    if let scroll = views[ident] as? UIScrollView {
      let horizontal = read("horizontal") as? Bool == true
      scroll.alwaysBounceHorizontal = horizontal
      scroll.alwaysBounceVertical = !horizontal
    }
    if let picture = view as? Picture {
      let fit = one("objectFit", "cover", ["contain", "fill"])
      picture.layer.contentsGravity = fit == "contain" ? .resizeAspect : fit == "fill" ? .resize : .resizeAspectFill
      load(ident, into: picture, source: read("src") as? String ?? "")
    }
    if let web = view as? WKWebView {
      let js = read("javaScriptEnabled") as? Bool ?? false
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
    if let liveRegion = read("accessibilityLiveRegion") as? String,
       liveRegion == "polite" || liveRegion == "assertive",
       let spoken = view.accessibilityLabel ?? (view as? UILabel)?.text,
       !spoken.isEmpty {
      UIAccessibility.post(notification: .announcement, argument: spoken)
    }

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

    if outlineStyle != "none", let target = views[ident] {
      let out = outlineOffset + outlineWidth
      let edge = CAShapeLayer()
      edge.name = "rcx-outline"
      let frame = target.bounds.insetBy(dx: -out + outlineWidth / 2, dy: -out + outlineWidth / 2)
      let corner = min(target.layer.cornerRadius, min(frame.width, frame.height) / 2)
      edge.path = UIBezierPath(roundedRect: frame, cornerRadius: max(0, corner)).cgPath
      edge.fillColor = nil
      edge.strokeColor = outlineColor.cgColor
      edge.lineWidth = outlineWidth
      if outlineStyle == "dashed" || outlineStyle == "dotted" {
        let dash = NSNumber(value: Double(outlineStyle == "dotted" ? outlineWidth : outlineWidth * 3))
        edge.lineDashPattern = [dash, dash]
      } else if outlineStyle != "solid" {
        unsupported("unsupported value outlineStyle: \(outlineStyle)")
      }
      target.layer.addSublayer(edge)
    }

    for key in props["unhandled"] as? [String] ?? [] where !seen.contains(key) {
      unsupported("\(type(of: view)) does not support style \(key)")
    }
  }

  func textViewDidChange(_ textView: UITextView) {
    (textView as? TextArea)?.syncPlaceholder()
    let ident = Int32(textView.tag)
    let data = try! JSONSerialization.data(withJSONObject: textView.text ?? "", options: .fragmentsAllowed)
    bridge.event(ident, name: "change", json: String(decoding: data, as: UTF8.self))
  }

  func scrollViewDidScroll(_ scroll: UIScrollView) {
    if let layers = scroll.layer.sublayers {
      var updated = false
      for layer in layers where layer.name == "rcx-skin" {
        if layer.frame != scroll.bounds {
          if !updated {
            CATransaction.begin()
            CATransaction.setDisableActions(true)
            updated = true
          }
          layer.frame = scroll.bounds
        }
      }
      if updated { CATransaction.commit() }
    }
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

  private func fitOutline(_ view: UIView, from old: CGSize) {
    for case let edge as CAShapeLayer in view.layer.sublayers ?? [] where edge.name == "rcx-outline" {
      guard let box = edge.path?.boundingBox else { continue }
      let frame = CGRect(x: box.minX, y: box.minY, width: view.bounds.width + box.width - old.width, height: view.bounds.height + box.height - old.height)
      edge.path = UIBezierPath(roundedRect: frame, cornerRadius: max(0, min(view.layer.cornerRadius, min(frame.width, frame.height) / 2))).cgPath
    }
  }

  func frame(_ ident: Int32, rect: CGRect, contentSize: CGSize) {
    guard let view = views[ident] else { return }
    let resized = view.bounds.size != rect.size
    let moved = view.frame != rect
    if resized || moved {
      view.transform = .identity
      let old = view.bounds.size
      view.frame = rect
      fitOutline(view, from: old)
      effects[ident]?.apply(to: view)
    }
    if let scroll = view as? UIScrollView {
      let targetContent = CGSize(width: max(rect.width, contentSize.width), height: max(rect.height, contentSize.height))
      if scroll.contentSize != targetContent {
        scroll.contentSize = targetContent
      }

      if resized {
        DispatchQueue.main.async { [weak self] in self?.scrollViewDidScroll(scroll) }
      }
    }
  }

  func measure(_ ident: Int32, maxWidth: CGFloat) -> CGSize {
    guard let view = views[ident] else { return .zero }
    let insets = (view as? UITextView)?.textContainerInset ?? .zero
    let horizontal = insets.left + insets.right
    let size = view.sizeThatFits(CGSize(width: maxWidth + horizontal, height: .greatestFiniteMagnitude))
    return CGSize(width: ceil(size.width - horizontal), height: ceil(size.height - insets.top - insets.bottom))
  }
}

final class Label: UILabel {
  var insets = UIEdgeInsets.zero
  var skin: UIImage?

  override func draw(_ rect: CGRect) {
    skin?.draw(in: bounds)
    super.draw(rect)
  }

  override func drawText(in rect: CGRect) {
    super.drawText(in: rect.inset(by: insets))
  }
}

final class Field: UITextField {
  var insets = UIEdgeInsets.zero

  override func textRect(forBounds bounds: CGRect) -> CGRect {
    bounds.inset(by: insets)
  }

  override func editingRect(forBounds bounds: CGRect) -> CGRect {
    bounds.inset(by: insets)
  }

  override func placeholderRect(forBounds bounds: CGRect) -> CGRect {
    bounds.inset(by: insets)
  }
}

final class Press: UITapGestureRecognizer {
  var ident: Int32 = 0
  var state_: ((UInt8) -> Void)?
  private var shade: CALayer?

  func clear() {
    shade?.removeFromSuperlayer()
    shade = nil
  }

  override func touchesBegan(_ touches: Set<UITouch>, with event: UIEvent) {
    super.touchesBegan(touches, with: event)
    state_?(1)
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
    state_?(0)
    clear()
  }

  override func touchesCancelled(_ touches: Set<UITouch>, with event: UIEvent) {
    super.touchesCancelled(touches, with: event)
    state_?(0)
    clear()
  }

  override func reset() {
    super.reset()
    state_?(0)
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

private var loggedUnsupported = Set<String>()
private let unsupportedLock = NSLock()

func unsupported(_ message: String) {
  unsupportedLock.lock()
  let shouldLog = loggedUnsupported.insert(message).inserted
  unsupportedLock.unlock()
  if shouldLog { NSLog("[rcx] %@", message) }
}

func splitTopLevel(_ text: String, separator: Character) -> [String] {
  var parts: [String] = []
  var current = ""
  var depth = 0
  for ch in text {
    if ch == "(" { depth += 1 }
    else if ch == ")" && depth > 0 { depth -= 1 }
    if depth == 0 && ch == separator {
      parts.append(current.trimmingCharacters(in: .whitespaces))
      current = ""
    } else {
      current.append(ch)
    }
  }
  if !current.isEmpty { parts.append(current.trimmingCharacters(in: .whitespaces)) }
  return parts
}

func parseColor(_ raw: String) -> UIColor? {
  let value = raw.trimmingCharacters(in: .whitespacesAndNewlines).lowercased()
  if value.isEmpty { return nil }
  if value == "transparent" { return .clear }
  if value.hasPrefix("#") {
    var full = String(value.dropFirst())
    if full.count == 3 || full.count == 4 { full = full.map { "\($0)\($0)" }.joined() }
    if full.count == 6 { full += "ff" }
    guard full.count == 8, let rgba = UInt32(full, radix: 16) else { return nil }
    let part = { (shift: UInt32) in CGFloat((rgba >> shift) & 255) / 255 }
    return UIColor(red: part(24), green: part(16), blue: part(8), alpha: part(0))
  }
  if value.hasPrefix("rgb(") || value.hasPrefix("rgba("),
     let open = value.firstIndex(of: "("),
     let close = value.lastIndex(of: ")"),
     close > open {
    let inner = String(value[value.index(after: open)..<close]).replacingOccurrences(of: "/", with: ",")
    let rawParts = inner.contains(",") ? inner.split(separator: ",") : inner.split(whereSeparator: { $0 == " " })
    let parts = rawParts.map { $0.trimmingCharacters(in: .whitespaces) }
    guard parts.count >= 3,
          let r = Double(parts[0]),
          let g = Double(parts[1]),
          let b = Double(parts[2]) else { return nil }
    var a = 1.0
    if parts.count >= 4 {
      let token = parts[3]
      if token.hasSuffix("%"), let pct = Double(token.dropLast()) { a = pct / 100.0 }
      else if let parsed = Double(token) { a = parsed }
    }
    return UIColor(
      red: CGFloat(max(0, min(1, r / 255.0))),
      green: CGFloat(max(0, min(1, g / 255.0))),
      blue: CGFloat(max(0, min(1, b / 255.0))),
      alpha: CGFloat(max(0, min(1, a)))
    )
  }
  switch value {
  case "black": return .black
  case "white": return .white
  case "red": return .red
  case "green": return .green
  case "blue": return .blue
  case "yellow": return .yellow
  case "cyan": return .cyan
  case "magenta": return .magenta
  case "gray", "grey": return .gray
  case "darkgray", "darkgrey": return .darkGray
  case "lightgray", "lightgrey": return .lightGray
  default: return nil
  }
}

final class TextArea: UITextView {
  private let placeholderLabel = UILabel()
  var placeholder: String? {
    didSet {
      placeholderLabel.text = placeholder
      syncPlaceholder()
    }
  }

  override init(frame: CGRect, textContainer: NSTextContainer?) {
    super.init(frame: frame, textContainer: textContainer)
    placeholderLabel.numberOfLines = 0
    placeholderLabel.textColor = .placeholderText
    placeholderLabel.isUserInteractionEnabled = false
    addSubview(placeholderLabel)
  }

  required init?(coder: NSCoder) {
    super.init(coder: coder)
  }

  override func layoutSubviews() {
    super.layoutSubviews()
    let inset = textContainerInset
    placeholderLabel.font = font
    placeholderLabel.textAlignment = textAlignment
    let width = max(0, bounds.width - inset.left - inset.right)
    let size = placeholderLabel.sizeThatFits(CGSize(width: width, height: .greatestFiniteMagnitude))
    placeholderLabel.frame = CGRect(x: inset.left, y: inset.top, width: width, height: size.height)
  }

  func syncPlaceholder() {
    placeholderLabel.isHidden = !(text ?? "").isEmpty || (placeholder ?? "").isEmpty
  }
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
  let background: String?
  let radius: CGFloat?
  let cornerRadii: [CGFloat?]
  let borderWidth: CGFloat?
  let sideWidths: [CGFloat?]
  let borderColor: String?
  let sideColors: [String?]
  let borderStyle: String?
  let sideStyles: [String?]

  init(transform: String, clip: String, mask: String, origin: String, shadow: String, image: String, filter: String, backdrop: String, read: (String) -> Any?) {
    self.transform = transform
    self.clip = clip
    self.mask = mask
    self.origin = origin
    self.shadow = shadow
    self.image = image
    self.filter = filter
    self.backdrop = backdrop
    if !shadow.isEmpty && shadow != "none" {
      let words = shadow.replacingOccurrences(of: "rgba?\\([^)]*\\)", with: " ", options: .regularExpression).split(separator: " ").map(String.init)
      let lengths = words.filter { $0.range(of: "^-?[0-9]*\\.?[0-9]+(px)?$", options: .regularExpression) != nil }.count
      let others = words.filter { $0.range(of: "^-?[0-9]*\\.?[0-9]+(px)?$", options: .regularExpression) == nil && !$0.hasPrefix("#") && $0 != "inset" }
      if !others.isEmpty || lengths < 2 || lengths > 4 { unsupported("unsupported value boxShadow: \(shadow)") }
    }
    if !mask.isEmpty && mask != "none" && !mask.hasPrefix("linear-gradient(") { unsupported("unsupported value maskImage: \(mask)") }
    if !clip.isEmpty && clip != "none" && !clip.contains("(") { unsupported("unsupported value clipPath: \(clip)") }
    for piece in backdrop.split(separator: ")") where !piece.trimmingCharacters(in: .whitespaces).hasPrefix("blur(") && piece.contains("(") {
      unsupported("unsupported value backdropFilter: \(piece))")
    }
    let sides = ["Top", "Right", "Bottom", "Left"]
    let corners = ["TopLeft", "TopRight", "BottomRight", "BottomLeft"]
    let size = { (key: String) -> CGFloat? in (read(key) as? NSNumber).map { CGFloat(truncating: $0) } }
    background = read("backgroundColor") as? String
    radius = size("borderRadius")
    cornerRadii = corners.map { size("border\($0)Radius") }
    borderWidth = size("borderWidth")
    sideWidths = sides.map { size("border\($0)Width") }
    borderColor = read("borderColor") as? String
    sideColors = sides.map { read("border\($0)Color") as? String }
    borderStyle = read("borderStyle") as? String
    sideStyles = sides.map { read("border\($0)Style") as? String }
  }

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
      default: unsupported("unsupported value transform: \(name)")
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
      unsupported("unsupported value clipPath: \(name)")
      return nil
    }
    let layer = CAShapeLayer()
    layer.path = path.cgPath
    if name == "path" && body.hasPrefix("evenodd") { layer.fillRule = .evenOdd }
    return layer
  }

  private func color(_ hex: String) -> UIColor {
    parseColor(hex) ?? .clear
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

    if size.width <= 0 || size.height <= 0 { return }
    let overlay = view is Picture || view is WKWebView
    let custom = !image.isEmpty
      || sideWidths.contains { $0 != nil }
      || sideStyles.contains { $0 != nil }
      || cornerRadii.contains { $0 != nil }
      || borderStyle != nil
      || (view is Label && (radius ?? 0) > 0)
    view.layer.sublayers?.filter { $0.name == "rcx-skin" }.forEach { $0.removeFromSuperlayer() }
    if let label = view as? Label {
      label.skin = nil
      label.setNeedsDisplay()
    }
    if !custom {
      if type(of: view) == UIView.self { view.layer.contents = nil }
      return
    }
    let r = cornerRadii.map { $0 ?? radius ?? 0 }
    let widths = sideWidths.map { $0 ?? borderWidth ?? 0 }
    let inks = sideColors.map { color($0 ?? borderColor ?? "#000000ff") }
    let w = size.width
    let h = size.height
    let picture = UIGraphicsImageRenderer(size: size).image { renderer in
      let context = renderer.cgContext
      let outer = rounded(CGRect(origin: .zero, size: size), r)
      context.saveGState()
      outer.addClip()
      if !overlay {
        color(background ?? "").setFill()
        outer.fill()
        drawGradient(context, size)
      }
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
      let styles = sideStyles.map { $0 ?? borderStyle ?? "solid" }
      for (index, points) in wedges.enumerated() where widths[index] > 0 && styles[index] != "none" && styles[index] != "hidden" {
        context.saveGState()
        context.addLines(between: points)
        context.closePath()
        context.clip()
        let t = widths[index]
        if styles[index] == "dashed" || styles[index] == "dotted" {
          let dash = styles[index] == "dotted" ? t : t * 3
          let middle = CGRect(x: widths[3] / 2, y: widths[0] / 2, width: max(0, w - (widths[3] + widths[1]) / 2), height: max(0, h - (widths[0] + widths[2]) / 2))
          let line = rounded(middle, r.map { max(0, $0 - t / 2) })
          line.lineWidth = t
          line.setLineDash([dash, dash], count: 2, phase: 0)
          inks[index].setStroke()
          line.stroke()
        } else {
          inks[index].setFill()
          ring.fill()
        }
        context.restoreGState()
      }
    }
    view.layer.borderWidth = 0
    if !overlay {
      view.backgroundColor = nil
      view.layer.cornerRadius = 0
    }
    if let label = view as? Label {
      label.skin = picture
    } else if type(of: view) == UIView.self {
      view.layer.contents = picture.cgImage
    } else {
      let layer = CALayer()
      layer.name = "rcx-skin"
      layer.frame = view.bounds
      layer.contents = picture.cgImage
      layer.zPosition = overlay ? 1 : -1
      view.layer.insertSublayer(layer, at: 0)
    }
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
    if !image.isEmpty && image != "none" && !radial && !image.hasPrefix("linear-gradient(") { unsupported("unsupported value backgroundImage: \(image)") }
    if !radial && !image.hasPrefix("linear-gradient(") { return }
    var parts = splitTopLevel(String(image.dropFirst(16).dropLast()), separator: ",")
    var angle: CGFloat = 180
    var center = CGPoint(x: size.width / 2, y: size.height / 2)
    if radial, let head = parts.first, head.contains("at ") {
      let point = (head.components(separatedBy: "at ").last ?? "").split(separator: " ").map(String.init)
      if let x = point.first { center.x = position(x, size.width) }
      if point.count > 1 { center.y = position(point[1], size.height) }
    }
    if let head = parts.first, !head.hasPrefix("#"), !head.hasPrefix("transparent"), !head.hasPrefix("rgb("), !head.hasPrefix("rgba(") {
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
    var parts = splitTopLevel(String(mask.dropFirst(prefix.count).dropLast()), separator: ",")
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
