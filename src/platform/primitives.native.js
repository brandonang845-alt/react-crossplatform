import { createElement, Children, isValidElement } from 'react'
import { resolve } from '../styles.js'

function extractRuns(children, inherited = {}, out = []) {
  for (const child of Children.toArray(children)) {
    if (typeof child === 'string' || typeof child === 'number') {
      out.push({ text: String(child), ...inherited })
    } else if (isValidElement(child) && child.props?.children !== undefined) {
      const merged = { ...inherited, ...resolve(child.props.className, child.props.style) }
      extractRuns(child.props.children, merged, out)
    }
  }
  return out
}

export const View = (props) => createElement('rcx-view', props)
export const Scroll = ({ horizontal = false, ...props }) => createElement('rcx-scroll', { ...props, horizontal })
export const Text = ({ children, href, headingRank, ...props }) => {
  const runs = extractRuns(children)
  const text = runs.map((run) => run.text).join('')
  const className = [headingRank && `rcx-h${headingRank}`, href && 'rcx-link', props.className].filter(Boolean).join(' ')
  return createElement('rcx-text', { ...props, ...(headingRank && { accessibilityRole: props.accessibilityRole ?? 'header' }), className, href, text, runs: runs.length > 1 ? runs : undefined })
}
export const TextBox = ({ value = '', multiline = false, ...props }) =>
  createElement('rcx-textbox', { ...props, value, multiline })
export const Switch = ({ checked = false, ...props }) => createElement('rcx-switch', { ...props, checked })
export const Checkbox = ({ checked = false, ...props }) => createElement('rcx-checkbox', { ...props, checked })
export const Image = (props) => createElement('rcx-image', props)
export const WebView = ({ src = '', html = '', javaScriptEnabled = true, ...props }) =>
  createElement('rcx-webview', { ...props, src, html, javaScriptEnabled })
