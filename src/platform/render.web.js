import { createElement } from 'react'
import { createRoot, hydrateRoot } from 'react-dom/client'

const base = `
:where(html, body, #root) { margin: 0; height: 100%; }
:where(#root, .rcx-view) { position: relative; box-sizing: border-box; min-width: 0; min-height: 0; border: 0 solid; }
:where(.rcx-text, .rcx-textbox, .rcx-image, .rcx-webview) { display: block; box-sizing: border-box; }
:where(.rcx-heading) { margin: 0; font-weight: 700; }
:where(.rcx-h1) { font-size: 32px; }
:where(.rcx-h2) { font-size: 24px; }
:where(.rcx-h3) { font-size: 18.72px; }
:where(.rcx-h4) { font-size: 16px; }
:where(.rcx-h5) { font-size: 13.28px; }
:where(.rcx-h6) { font-size: 10.72px; }
:where(.rcx-link) { color: #2563eb; text-decoration: underline; cursor: pointer; }
:where(.rcx-image) { object-fit: cover; }
:where(.rcx-webview) { border: 0; width: 100%; }
:where(.rcx-scroll) { overflow: auto; }
:where(.rcx-scroll-horizontal) { display: flex; flex-direction: row; overflow-x: auto; overflow-y: hidden; }
:where(.rcx-textbox, .rcx-switch, .rcx-checkbox) { margin: 0; font: inherit; }
:where(.rcx-textbox-multiline) { resize: vertical; }
:where(.rcx-button) { padding: 10px 16px; border-radius: 8px; background: #2563eb; display: flex; flex-direction: column; align-items: center; cursor: pointer; user-select: none; }
:where(.rcx-button-disabled) { opacity: 0.5; cursor: not-allowed; }
:where(.rcx-button-text) { color: #fff; font-weight: 600; }
`

function crash(error) {
  document.body.textContent = String(error?.stack ?? error)
}

export function render(App) {
  addEventListener('error', (event) => event.error && crash(event.error))
  addEventListener('unhandledrejection', (event) => crash(event.reason))
  const style = document.createElement('style')
  style.textContent = base
  document.head.prepend(style)
  const container = document.getElementById('root')
  if (container.hasChildNodes()) {
    hydrateRoot(container, createElement(App))
  } else {
    createRoot(container).render(createElement(App))
  }
}
