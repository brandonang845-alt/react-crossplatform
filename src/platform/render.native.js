import { createElement } from 'react'
import Reconciler from 'react-reconciler'
import { DefaultEventPriority, LegacyRoot, NoEventPriority } from 'react-reconciler/constants'
import { flushPendingStylesheets, normalizeInlineStyle } from '../styles.js'

const CREATE = 0
const UPDATE = 1
const INSERT = 2
const REMOVE = 3

const ALLOWED_URL_SCHEMES = new Set(['http:', 'https:', 'mailto:', 'tel:', 'sms:'])

let ops = []
let nextId = 1
let priority = NoEventPriority
const live = new Map()

function element(type) {
  if (type.startsWith('rcx-')) return type.slice(4)
  throw new Error(`<${type}> only works on web`)
}

function isAllowedUrl(href) {
  if (typeof href !== 'string') return false
  const match = href.trim().match(/^([a-z][a-z0-9+.-]*:)/i)
  return Boolean(match && ALLOWED_URL_SCHEMES.has(match[1].toLowerCase()))
}

function press(props) {
  const event = {
    button: 0,
    defaultPrevented: false,
    preventDefault() {
      this.defaultPrevented = true
    }
  }
  props.onPress?.(event)
  props.onClick?.(event)
  if (!event.defaultPrevented && isAllowedUrl(props.href)) globalThis.__rcxOpenUrl?.(props.href.trim())
}

function extractText(children) {
  if (typeof children === 'string' || typeof children === 'number') return String(children)
  if (Array.isArray(children)) return children.map(extractText).join('')
  if (children && typeof children === 'object' && children.props?.children !== undefined) return extractText(children.props.children)
  return ''
}

function encode(props) {
  const {
    text,
    runs,
    href,
    value,
    checked,
    scrollEventStep,
    placeholder,
    multiline,
    horizontal,
    src,
    html,
    javaScriptEnabled,
    disabled,
    accessible,
    accessibilityLabel,
    accessibilityHint,
    accessibilityRole,
    accessibilityState,
    accessibilityValue,
    accessibilityLiveRegion,
    accessibilityElementsHidden,
    importantForAccessibility
  } = props
  const resolvedText = text !== undefined ? text : href !== undefined && props.children !== undefined ? extractText(props.children) : undefined
  flushPendingStylesheets()
  const style = normalizeInlineStyle(props.style)
  return {
    id: props.id,
    className: props.className,
    ...style,
    styled: Object.keys(style ?? {}),
    text: resolvedText,
    runs,
    href,
    value,
    checked,
    scrollEventStep,
    placeholder,
    multiline,
    horizontal,
    src,
    html,
    javaScriptEnabled,
    disabled: Boolean(disabled || accessibilityState?.disabled),
    accessible,
    accessibilityLabel,
    accessibilityHint,
    accessibilityRole: accessibilityRole ?? (href ? 'link' : undefined),
    accessibilityState,
    accessibilityValue,
    accessibilityLiveRegion,
    accessibilityElementsHidden,
    importantForAccessibility,
    pressable: !disabled && !accessibilityState?.disabled && Boolean(props.onPress || props.onClick || href),
    scrollable: Boolean(props.onScroll)
  }
}

function safeParseJson(json) {
  if (typeof json !== 'string' || !json.length) return undefined
  try {
    return JSON.parse(json)
  } catch (error) {
    globalThis.__rcxLog?.(`invalid event payload: ${error?.message ?? error}`)
    return undefined
  }
}

const insert = (parent, child, before) => ops.push([INSERT, parent.id, child.id, before?.id ?? 0])
const remove = (parent, child) => ops.push([REMOVE, parent.id, child.id])
const none = () => {}
const no = () => false
const context = {}

const reconciler = Reconciler({
  rendererPackageName: 'react-crossplatform',
  rendererVersion: '1.0.0',
  supportsMutation: true,
  supportsPersistence: false,
  supportsHydration: false,
  supportsMicrotasks: true,
  scheduleMicrotask: typeof queueMicrotask === 'function' ? queueMicrotask : (fn) => Promise.resolve().then(fn),
  isPrimaryRenderer: true,
  noTimeout: -1,
  scheduleTimeout: (fn, ms) => setTimeout(fn, ms),
  cancelTimeout: (id) => clearTimeout(id),
  createInstance(type, props) {
    const instance = { id: nextId++, props }
    live.set(instance.id, instance)
    ops.push([CREATE, instance.id, element(type), encode(props)])
    return instance
  },
  createTextInstance(text) {
    const instance = { id: nextId++, props: { text } }
    live.set(instance.id, instance)
    ops.push([CREATE, instance.id, 'text', encode(instance.props)])
    return instance
  },
  commitTextUpdate(instance, previous, text) {
    instance.props = { text }
    ops.push([UPDATE, instance.id, encode(instance.props)])
  },
  hideTextInstance(instance) {
    ops.push([UPDATE, instance.id, { ...encode(instance.props), display: 'none' }])
  },
  unhideTextInstance(instance, text) {
    ops.push([UPDATE, instance.id, encode({ text })])
  },
  appendInitialChild: insert,
  appendChild: insert,
  appendChildToContainer: insert,
  insertBefore: insert,
  insertInContainerBefore: insert,
  removeChild: remove,
  removeChildFromContainer: remove,
  commitUpdate(instance, type, previous, props) {
    instance.props = props
    ops.push([UPDATE, instance.id, encode(props)])
  },
  hideInstance(instance) {
    ops.push([UPDATE, instance.id, { ...encode(instance.props), display: 'none' }])
  },
  unhideInstance(instance, props) {
    ops.push([UPDATE, instance.id, encode(props)])
  },
  detachDeletedInstance: (instance) => live.delete(instance.id),
  clearContainer: none,
  finalizeInitialChildren: no,
  shouldSetTextContent: no,
  getRootHostContext: () => context,
  getChildHostContext: () => context,
  getPublicInstance: (instance) => instance,
  prepareForCommit: () => null,
  resetAfterCommit() {
    if (!ops.length) return
    const batch = ops
    ops = []
    globalThis.__rcxCommit(JSON.stringify(batch))
  },
  preparePortalMount: none,
  setCurrentUpdatePriority: (next) => (priority = next),
  getCurrentUpdatePriority: () => priority,
  resolveUpdatePriority: () => priority || DefaultEventPriority,
  resolveEventType: () => null,
  resolveEventTimeStamp: () => -1.1,
  trackSchedulerEvent: none,
  shouldAttemptEagerTransition: no,
  requestPostPaintCallback: none,
  maySuspendCommit: no,
  maySuspendCommitOnUpdate: no,
  maySuspendCommitInSyncRender: no,
  preloadInstance: () => true,
  startSuspendingCommit: () => null,
  suspendInstance: none,
  suspendOnActiveViewTransition: none,
  waitForCommitToBeReady: () => null,
  getSuspendedCommitReason: () => null,
  getInstanceFromNode: () => null,
  beforeActiveInstanceBlur: none,
  afterActiveInstanceBlur: none,
  prepareScopeUpdate: none,
  getInstanceFromScope: () => null,
  resetFormInstance: none,
  NotPendingTransition: null,
  HostTransitionContext: { $$typeof: Symbol.for('react.context'), _currentValue: null, _currentValue2: null }
})

export function render(App) {
  const report = (error) => globalThis.__rcxLog(String(error?.stack ?? error))
  const crash = (error) => setTimeout(() => {
    throw error
  })
  const root = reconciler.createContainer({ id: 0 }, LegacyRoot, null, false, null, '', crash, report, report, none, null)
  globalThis.__rcxEvent = (id, name, json) => {
    const props = live.get(id)?.props
    if (!props) return
    const isScroll = name === 'scroll'
    priority = isScroll ? DefaultEventPriority : 2
    try {
      if (name === 'press' && !props.disabled && !props.accessibilityState?.disabled) {
        press(props)
      } else if (isScroll) {
        const payload = safeParseJson(json)
        if (payload !== undefined) props.onScroll?.(payload)
      } else if (name === 'change') {
        const payload = safeParseJson(json)
        if (payload !== undefined) props.onChange?.(payload)
      } else if (name === 'load') {
        const payload = safeParseJson(json)
        if (payload !== undefined) props.onLoad?.(payload)
      }
    } finally {
      priority = NoEventPriority
      if (!isScroll) reconciler.flushSyncWork()
    }
  }
  reconciler.updateContainerSync(createElement(App), root, null, null)
  reconciler.flushSyncWork()
}
