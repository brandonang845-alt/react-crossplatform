import type { ComponentType, ReactElement, ReactNode } from 'react'

export type AccessibilityRole =
  | 'none'
  | 'button'
  | 'link'
  | 'search'
  | 'image'
  | 'imagebutton'
  | 'text'
  | 'header'
  | 'checkbox'
  | 'switch'
  | 'summary'
  | 'alert'
  | 'tablist'
  | 'tab'
  | 'menu'
  | 'menuitem'
  | 'progressbar'
  | 'list'
  | 'listitem'

export interface AccessibilityState {
  disabled?: boolean
  selected?: boolean
  checked?: boolean | 'mixed'
  busy?: boolean
  expanded?: boolean
}

export interface AccessibilityValue {
  min?: number
  max?: number
  now?: number
  text?: string
}

export type AccessibilityLiveRegion = 'none' | 'polite' | 'assertive'
export type ImportantForAccessibility = 'auto' | 'yes' | 'no' | 'no-hide-descendants'

export interface AccessibilityProps {
  accessible?: boolean
  accessibilityLabel?: string
  accessibilityHint?: string
  accessibilityRole?: AccessibilityRole
  accessibilityState?: AccessibilityState
  accessibilityValue?: AccessibilityValue
  accessibilityLiveRegion?: AccessibilityLiveRegion
  accessibilityElementsHidden?: boolean
  importantForAccessibility?: ImportantForAccessibility
}

export type Length = number | string

export type Style = Record<string, Length | number | undefined>

export interface BaseProps extends AccessibilityProps {
  className?: string
  style?: Style
}

export interface PressEvent {
  button?: number
  defaultPrevented?: boolean
  preventDefault?: () => void
}

export interface ScrollEvent {
  x?: number
  y: number
  width?: number
  height: number
}

export interface ViewProps extends BaseProps {
  children?: ReactNode
  disabled?: boolean
  onPress?: (event?: PressEvent) => void
  onClick?: (event?: PressEvent) => void
}

export interface ScrollProps extends BaseProps {
  children?: ReactNode
  horizontal?: boolean
  onScroll?: (event: ScrollEvent) => void
}

export interface TextProps extends BaseProps {
  children?: ReactNode
  href?: string
  headingRank?: 1 | 2 | 3 | 4 | 5 | 6
  target?: string
  rel?: string
  onPress?: (event?: PressEvent) => void
  onClick?: (event?: PressEvent) => void
}

export interface TextBoxProps extends BaseProps {
  value?: string
  placeholder?: string
  disabled?: boolean
  multiline?: boolean
  rows?: number
  onChange?: (value: string) => void
}

export interface ToggleProps extends BaseProps {
  checked?: boolean
  disabled?: boolean
  onChange?: (checked: boolean) => void
}

export interface ButtonProps extends BaseProps {
  children?: ReactNode
  textClassName?: string
  disabled?: boolean
  onPress?: (event?: PressEvent) => void
  onClick?: (event?: PressEvent) => void
}

export interface ListProps<T = unknown> extends BaseProps {
  data: T[]
  itemHeight?: number
  getItemSize?: (item: T, index: number) => number
  horizontal?: boolean
  overscan?: number
  renderItem: (item: T, index: number) => ReactNode
  onScroll?: (event: ScrollEvent) => void
}

export interface ImageProps extends BaseProps {
  src?: string
  alt?: string
}

export interface WebViewProps extends BaseProps {
  src?: string
  html?: string
  title?: string
  javaScriptEnabled?: boolean
  sandbox?: string
  allow?: string
  onLoad?: (url: string) => void
}

export interface NativeRef {
  readonly __rcxRef: string
  release(): void
  [method: string]: unknown
}

export interface StreamHandlers<T = unknown> {
  onData?: (chunk: T) => void
  onEnd?: (finalValue?: T) => void
  onError?: (error: Error) => void
}

export type BinaryBuffer = ArrayBuffer | ArrayBufferView

export function native<Spec>(name: string): Spec
export function render(App: ComponentType): void
export function Button(props: ButtonProps): ReactElement
export function List<T>(props: ListProps<T>): ReactElement
export function WebView(props: WebViewProps): ReactElement

export function createSharedBuffer(byteLength: number): ArrayBuffer
export function releaseSharedBuffer(buffer: ArrayBuffer): void
