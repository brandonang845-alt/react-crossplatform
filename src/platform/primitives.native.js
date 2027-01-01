import { createElement, Children, isValidElement } from 'react'
import { resolve, loadStylesheet } from '../styles.js'

loadStylesheet([
  ':where(.rcx-switch) { width: 51px; height: 31px; padding: 2px; border-radius: 16px; background-color: #d1d5db; transition: background-color 0.15s; }',
  ':where(.rcx-switch-checked) { background-color: #2563eb; }',
  ':where(.rcx-switch-thumb) { width: 27px; height: 27px; border-radius: 14px; background-color: #ffffff; margin-left: 0px; transition: margin-left 0.15s; }',
  ':where(.rcx-switch-checked > .rcx-switch-thumb) { margin-left: 20px; }',
  ':where(.rcx-checkbox) { width: 22px; height: 22px; border-width: 2px; border-color: #6b7280; border-radius: 4px; display: flex; align-items: center; justify-content: center; }',
  ':where(.rcx-checkbox-checked) { background-color: #2563eb; border-color: #2563eb; }',
  ':where(.rcx-checkbox-mark) { color: #ffffff; font-size: 14px; font-weight: 700; }',
  ':where(.rcx-toggle-disabled) { opacity: 0.5; }'
].join('\n'))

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
const toggle = (role, part) =>
  ({ checked = false, onChange, disabled = false, className, accessibilityState, ...props }) =>
    createElement(
      View,
      {
        ...props,
        className: [`rcx-${role}`, checked && `rcx-${role}-checked`, disabled && 'rcx-toggle-disabled', className].filter(Boolean).join(' '),
        checked,
        disabled,
        accessible: props.accessible ?? true,
        accessibilityRole: props.accessibilityRole ?? role,
        accessibilityState: { ...accessibilityState, checked, disabled },
        onPress: () => onChange?.(!checked)
      },
      part(checked)
    )

export const Switch = toggle('switch', () => createElement('rcx-view', { className: 'rcx-switch-thumb' }))
export const Checkbox = toggle('checkbox', (checked) => checked ? createElement('rcx-text', { className: 'rcx-checkbox-mark', text: '\u2713' }) : null)
export const Image = (props) => createElement('rcx-image', props)
export const WebView = ({ src = '', html = '', javaScriptEnabled = true, ...props }) =>
  createElement('rcx-webview', { ...props, src, html, javaScriptEnabled })
