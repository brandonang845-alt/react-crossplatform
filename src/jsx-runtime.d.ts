import type { ReactElement } from 'react'
import type {
  ButtonProps,
  ImageProps,
  ListProps,
  ScrollProps,
  TextBoxProps,
  TextProps,
  ToggleProps,
  ViewProps,
  WebViewProps
} from './index.d.ts'

export { Fragment } from 'react'

export function jsx(type: unknown, props: Record<string, unknown>, key?: string | number | null): ReactElement
export function jsxs(type: unknown, props: Record<string, unknown>, key?: string | number | null): ReactElement

export namespace JSX {
  type Element = ReactElement
  interface IntrinsicElements {
    view: ViewProps
    text: TextProps
    scroll: ScrollProps
    textbox: TextBoxProps
    switch: ToggleProps
    checkbox: ToggleProps
    button: ButtonProps
    list: ListProps<any>
    image: ImageProps
    webview: WebViewProps
  }
}
