import { createElement, useEffect, useRef } from 'react'

const names = (base, extra = '') => `${base} ${extra}`.trim()

const roleMap = {
  none: 'presentation',
  image: 'img',
  imagebutton: 'button',
  header: 'heading',
  text: undefined
}

function splitProps(raw) {
  const {
    accessible,
    accessibilityLabel,
    accessibilityHint,
    accessibilityRole,
    accessibilityState,
    accessibilityValue,
    accessibilityLiveRegion,
    accessibilityElementsHidden,
    importantForAccessibility,
    ...rest
  } = raw
  const a11y = {}
  if (accessibilityLabel !== undefined) a11y['aria-label'] = accessibilityLabel
  if (accessibilityHint !== undefined) a11y['aria-description'] = accessibilityHint
  if (accessibilityRole !== undefined) {
    const mapped = accessibilityRole in roleMap ? roleMap[accessibilityRole] : accessibilityRole
    if (mapped !== undefined) a11y.role = mapped
  }
  if (accessibilityState) {
    if (accessibilityState.disabled !== undefined) a11y['aria-disabled'] = accessibilityState.disabled
    if (accessibilityState.selected !== undefined) a11y['aria-selected'] = accessibilityState.selected
    if (accessibilityState.checked !== undefined) a11y['aria-checked'] = accessibilityState.checked
    if (accessibilityState.busy !== undefined) a11y['aria-busy'] = accessibilityState.busy
    if (accessibilityState.expanded !== undefined) a11y['aria-expanded'] = accessibilityState.expanded
  }
  if (accessibilityValue) {
    if (accessibilityValue.min !== undefined) a11y['aria-valuemin'] = accessibilityValue.min
    if (accessibilityValue.max !== undefined) a11y['aria-valuemax'] = accessibilityValue.max
    if (accessibilityValue.now !== undefined) a11y['aria-valuenow'] = accessibilityValue.now
    if (accessibilityValue.text !== undefined) a11y['aria-valuetext'] = accessibilityValue.text
  }
  if (accessibilityLiveRegion && accessibilityLiveRegion !== 'none') a11y['aria-live'] = accessibilityLiveRegion
  if (accessibilityElementsHidden || importantForAccessibility === 'no-hide-descendants') a11y['aria-hidden'] = true
  if (accessible === false) a11y.tabIndex = -1
  return { props: rest, a11y }
}

export const View = ({ className, onPress, onClick, disabled = false, ...raw }) => {
  const { props, a11y } = splitProps(raw)
  const interactive = !disabled && Boolean(onPress || onClick)
  const fire = (e) => {
    if (disabled) return
    onPress?.(e)
    onClick?.(e)
  }
  return createElement('div', {
    ...props,
    ...a11y,
    className: names('rcx-view', className),
    onClick: interactive ? fire : undefined,
    role: a11y.role ?? (interactive || disabled ? 'button' : undefined),
    tabIndex: a11y.tabIndex ?? (interactive ? 0 : undefined),
    'aria-disabled': disabled ? true : a11y['aria-disabled'],
    onKeyDown: interactive
      ? (e) => {
          if (e.key === 'Enter' || e.key === ' ') {
            e.preventDefault()
            fire(e)
          }
        }
      : undefined
  })
}

export function Scroll({ className, onScroll, horizontal = false, scrollEventStep, ...raw }) {
  const { props, a11y } = splitProps(raw)
  const ref = useRef(null)
  const latest = useRef(onScroll)
  latest.current = onScroll
  const report = () => {
    if (!ref.current) return
    latest.current?.({
      x: ref.current.scrollLeft,
      y: ref.current.scrollTop,
      width: ref.current.clientWidth,
      height: ref.current.clientHeight
    })
  }
  useEffect(() => {
    const observer = new ResizeObserver(report)
    observer.observe(ref.current)
    return () => observer.disconnect()
  }, [])
  return createElement('div', {
    ...props,
    ...a11y,
    ref,
    onScroll: report,
    className: names(horizontal ? 'rcx-view rcx-scroll rcx-scroll-horizontal' : 'rcx-view rcx-scroll', className)
  })
}

export const Text = ({ className, href, target, rel, headingRank, onPress, onClick, ...raw }) => {
  const { props, a11y } = splitProps(raw)
  const clickable = Boolean(href || onPress || onClick)
  const fire = (e) => {
    onPress?.(e)
    onClick?.(e)
  }
  const heading = headingRank ? `rcx-heading rcx-h${headingRank}` : ''
  if (headingRank && href) {
    const { children, ...outer } = props
    return createElement(
      `h${headingRank}`,
      { ...outer, ...a11y, className: names(`rcx-text ${heading}`, className) },
      createElement('a', { href, target, rel: rel ?? (target === '_blank' ? 'noopener noreferrer' : undefined), className: 'rcx-link', onClick: fire }, children)
    )
  }
  return createElement(headingRank ? `h${headingRank}` : href ? 'a' : 'span', {
    ...props,
    ...a11y,
    href,
    target,
    rel: rel ?? (target === '_blank' ? 'noopener noreferrer' : undefined),
    className: names(href ? 'rcx-text rcx-link' : `rcx-text ${heading}`.trim(), className),
    role: a11y.role ?? (!href && clickable ? 'button' : undefined),
    tabIndex: a11y.tabIndex ?? (!href && clickable ? 0 : undefined),
    onClick: clickable ? fire : undefined,
    onKeyDown: !href && clickable
      ? (e) => {
          if (e.key === 'Enter' || e.key === ' ') {
            e.preventDefault()
            fire(e)
          }
        }
      : undefined
  })
}

export const TextBox = ({ className, value = '', onChange, disabled = false, multiline = false, rows, ...raw }) => {
  const { props, a11y } = splitProps(raw)
  if (multiline) {
    return createElement('textarea', {
      ...props,
      ...a11y,
      value,
      disabled,
      rows,
      className: names('rcx-textbox rcx-textbox-multiline', className),
      onChange: (e) => onChange?.(e.target.value)
    })
  }
  return createElement('input', {
    ...props,
    ...a11y,
    type: 'text',
    value,
    disabled,
    className: names('rcx-textbox', className),
    onChange: (e) => onChange?.(e.target.value)
  })
}

const toggle = (role) =>
  ({ className, checked = false, onChange, disabled = false, ...raw }) => {
    const { props, a11y } = splitProps(raw)
    return createElement('input', {
      ...props,
      ...a11y,
      type: 'checkbox',
      role,
      checked,
      disabled,
      className: names(`rcx-${role}`, className),
      onChange: (e) => onChange?.(e.target.checked)
    })
  }

export const Switch = toggle('switch')
export const Checkbox = toggle('checkbox')

export const Image = ({ className, alt = '', ...raw }) => {
  const { props, a11y } = splitProps(raw)
  return createElement('img', {
    ...props,
    ...a11y,
    alt: alt || a11y['aria-label'] || '',
    className: names('rcx-image', className)
  })
}

export const WebView = ({ className, src, html, title, javaScriptEnabled, sandbox, allow, onLoad, ...raw }) => {
  const { props, a11y } = splitProps(raw)
  const resolvedSandbox = sandbox ?? (javaScriptEnabled === false ? '' : undefined)
  return createElement('iframe', {
    ...props,
    ...a11y,
    src: html ? undefined : src,
    srcDoc: html || undefined,
    title: title ?? a11y['aria-label'] ?? 'WebView',
    sandbox: resolvedSandbox,
    allow,
    onLoad: onLoad ? () => onLoad(src ?? '') : undefined,
    className: names('rcx-webview', className)
  })
}
